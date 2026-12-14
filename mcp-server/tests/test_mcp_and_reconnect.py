"""Integration, auto-reconnect, Streamable HTTP, and cross-agent memory tests for synapse-ue-mcp."""

from __future__ import annotations

import json
import os
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

SRC_DIR = Path(__file__).resolve().parents[1] / "src"
sys.path.insert(0, str(SRC_DIR))

from synapse_ue_mcp.client import UEBridgeClient
from synapse_ue_mcp.server import SynapseMcpApp, serve_http


def _start_mock_ue_server(token: str, project_dir: Path, pid: int) -> tuple[ThreadingHTTPServer, int]:
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, format: str, *args: Any) -> None:
            return

        def do_GET(self) -> None:
            if self.path == "/synapse/health":
                body = json.dumps({"ok": True, "project": "DemoUE", "pid": pid, "map": "MainMap"}).encode("utf-8")
                self.send_response(HTTPStatus.OK)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_response(HTTPStatus.NOT_FOUND)
            self.end_headers()

        def do_POST(self) -> None:
            if self.headers.get("Authorization") != f"Bearer {token}":
                body = json.dumps({"ok": False, "error": "Unauthorized"}).encode("utf-8")
                self.send_response(HTTPStatus.FORBIDDEN)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            length = int(self.headers.get("Content-Length") or "0")
            req = json.loads(self.rfile.read(length).decode("utf-8"))
            resp = json.dumps(
                {
                    "ok": True,
                    "result": {
                        "echoMethod": req["method"],
                        "params": req.get("params", {}),
                        "servedByPid": pid,
                    },
                }
            ).encode("utf-8")
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(resp)))
            self.end_headers()
            self.wfile.write(resp)

    srv = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()

    ep_dir = project_dir / "Saved" / "SynapseBridge"
    ep_dir.mkdir(parents=True, exist_ok=True)
    (ep_dir / "endpoint.json").write_text(
        json.dumps(
            {
                "host": "127.0.0.1",
                "port": port,
                "token": token,
                "pid": pid,
                "project": "DemoUE",
                "projectDir": str(project_dir),
                "engineVersion": "5.7.4",
            }
        ),
        encoding="utf-8",
    )
    return srv, port


class TestSynapseUeMcp(unittest.TestCase):
    def test_auto_reconnect_across_editor_restart_and_port_change(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp)
            srv1, port1 = _start_mock_ue_server("tok-1", proj, pid=1001)
            client = UEBridgeClient(project_dir=proj, retry_delays=(0.05, 0.1))

            res1 = client.call("blueprint.inspect", {"assetPath": "/Game/BP_Hero"})
            self.assertEqual(res1["servedByPid"], 1001)

            # Simulate Unreal Editor closing / restarting on a brand new port & token
            srv1.shutdown()
            srv1.server_close()
            srv2, port2 = _start_mock_ue_server("tok-2", proj, pid=2002)
            try:
                self.assertNotEqual(port1, port2)
                res2 = client.call("anim.setup_motion_matching", {"name": "MM_Locomotion"})
                self.assertEqual(res2["servedByPid"], 2002)
                self.assertEqual(res2["echoMethod"], "anim.setup_motion_matching")
            finally:
                srv2.shutdown()
                srv2.server_close()

    def test_offline_cross_agent_shared_memory_and_uproject(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp)
            (proj / "DemoGame.uproject").write_text(
                json.dumps({"FileVersion": 3, "EngineAssociation": "5.7", "Plugins": [{"Name": "PoseSearch", "Enabled": True}]}),
                encoding="utf-8",
            )
            client = UEBridgeClient(project_dir=proj, retry_delays=())
            app = SynapseMcpApp(client=client, project_dir=proj)

            # Antigravity writes state offline
            app.call_tool(
                "memory_write",
                {
                    "agent": "antigravity",
                    "activeGoal": "Build Motion Matching locomotion + BP_Character",
                    "completedTasks": ["Created PSD_Locomotion database"],
                    "pendingTasks": ["Wire camera lag in BP_Character"],
                    "activeAssets": ["/Game/Anim/PSD_Locomotion"],
                    "decisions": ["Use 4-component PCAKDTree"],
                    "summary": "Configured PoseSearch DB",
                },
            )

            # Claude reads shared memory later cleanly
            mem = app.call_tool("memory_read", {})
            self.assertEqual(mem["lastAgent"], "antigravity")
            self.assertIn("Created PSD_Locomotion database", mem["completedTasks"])
            self.assertTrue((proj / "Saved" / "SynapseBridge" / "AGENT_MEMORY.md").is_file())

            search = app.call_tool("memory_search", {"query": "PCAKDTree"})
            self.assertEqual(search["count"], 1)

            uproj = app.call_tool("uproject_inspect", {})
            self.assertEqual(uproj["projectName"], "DemoGame")
            self.assertEqual(uproj["engineAssociation"], "5.7")

    def test_streamable_http_mcp_protocol_and_auth(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp)
            srv_ue, _ = _start_mock_ue_server("ue-tok", proj, pid=3003)
            client = UEBridgeClient(project_dir=proj, retry_delays=(0.05,))
            app = SynapseMcpApp(client=client, project_dir=proj)
            mcp_srv = serve_http(app, host="127.0.0.1", port=0, auth_token="secret-mcp")
            t = threading.Thread(target=mcp_srv.serve_forever, daemon=True)
            t.start()
            mcp_port = mcp_srv.server_address[1]

            try:
                # Rejects unauthenticated request
                bad_req = urllib.request.Request(
                    f"http://127.0.0.1:{mcp_port}/mcp",
                    data=b'{"jsonrpc":"2.0","id":1,"method":"ping"}',
                    method="POST",
                )
                with self.assertRaises(urllib.error.HTTPError) as ctx:
                    urllib.request.urlopen(bad_req, timeout=3)
                self.assertEqual(ctx.exception.code, 401)

                # Valid initialize + tools/call
                def rpc(payload: dict[str, Any]) -> dict[str, Any]:
                    req = urllib.request.Request(
                        f"http://127.0.0.1:{mcp_port}/mcp",
                        data=json.dumps(payload).encode("utf-8"),
                        method="POST",
                        headers={
                            "Content-Type": "application/json",
                            "Authorization": "Bearer secret-mcp",
                        },
                    )
                    with urllib.request.urlopen(req, timeout=3) as resp:
                        return json.loads(resp.read().decode("utf-8"))

                init = rpc({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-03-26"}})
                self.assertEqual(init["result"]["serverInfo"]["name"], "synapse-ue-mcp")

                tools = rpc({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})
                names = {item["name"] for item in tools["result"]["tools"]}
                self.assertIn("blueprint_inspect", names)
                self.assertIn("anim_setup_motion_matching", names)
                self.assertIn("memory_read", names)

                call = rpc(
                    {
                        "jsonrpc": "2.0",
                        "id": 3,
                        "method": "tools/call",
                        "params": {"name": "world_inspect", "arguments": {"limit": 50}},
                    }
                )
                self.assertFalse(call["result"]["isError"])
                parsed_text = json.loads(call["result"]["content"][0]["text"])
                self.assertEqual(parsed_text["echoMethod"], "world.inspect")
            finally:
                mcp_srv.shutdown()
                mcp_srv.server_close()
                srv_ue.shutdown()
                srv_ue.server_close()

    def test_rejects_stale_pid_endpoint_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            proj = Path(tmp)
            srv_live, live_port = _start_mock_ue_server("live-tok", proj, pid=4004)
            try:
                stale_file = proj / "Saved" / "SynapseBridge" / "stale_ep.json"
                stale_file.write_text(
                    json.dumps(
                        {
                            "host": "127.0.0.1",
                            "port": live_port,
                            "token": "dead-tok",
                            "pid": 999999,
                            "project": "DemoUE",
                            "projectDir": str(proj),
                        }
                    ),
                    encoding="utf-8",
                )
                client = UEBridgeClient(project_dir=proj, endpoint_file=stale_file, retry_delays=())
                ep, health = client.discover_endpoint()
                # Must skip stale_file (pid 999999 != health.pid 4004) and pick live endpoint.json
                self.assertIsNotNone(ep)
                self.assertIsNotNone(health)
                assert ep is not None
                self.assertEqual(ep.pid, 4004)
                self.assertEqual(ep.token, "live-tok")
            finally:
                srv_live.shutdown()
                srv_live.server_close()


if __name__ == "__main__":
    unittest.main()
