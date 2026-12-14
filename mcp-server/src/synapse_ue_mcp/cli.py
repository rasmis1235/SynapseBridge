"""CLI entrypoint for synapse-ue-mcp (stdio + Streamable HTTP transports)."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from synapse_ue_mcp import __version__
from synapse_ue_mcp.client import UEBridgeClient
from synapse_ue_mcp.server import SynapseMcpApp, serve_http, serve_stdio


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="synapse-ue-mcp",
        description="Auto-reconnecting MCP server & shared memory bridge for UE5 SynapseBridge.",
    )
    parser.add_argument("--project", default=os.environ.get("SYNAPSE_UE_PROJECT"), help="Path to UE5 project directory.")
    parser.add_argument("--endpoint", default=os.environ.get("SYNAPSE_UE_ENDPOINT"), help="Explicit Saved/SynapseBridge/endpoint.json path.")
    parser.add_argument("--http", action="store_true", help="Run Streamable HTTP MCP server (/mcp) instead of stdio.")
    parser.add_argument("--host", default="127.0.0.1", help="HTTP bind host (default: 127.0.0.1).")
    parser.add_argument("--port", type=int, default=8765, help="HTTP bind port (default: 8765).")
    parser.add_argument("--auth-token", default=os.environ.get("SYNAPSE_MCP_TOKEN"), help="Optional Bearer token for HTTP mode.")
    parser.add_argument("--version", action="version", version=f"synapse-ue-mcp {__version__}")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    project_dir = Path(args.project).resolve() if args.project else None
    endpoint_file = Path(args.endpoint).resolve() if args.endpoint else None

    client = UEBridgeClient(project_dir=project_dir, endpoint_file=endpoint_file)
    app = SynapseMcpApp(client=client, project_dir=project_dir)

    if args.http:
        srv = serve_http(app, host=args.host, port=args.port, auth_token=args.auth_token)
        print(f"synapse-ue-mcp HTTP listening on http://{args.host}:{args.port}/mcp", file=sys.stderr)
        try:
            srv.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            srv.server_close()
        return 0

    return serve_stdio(app)
