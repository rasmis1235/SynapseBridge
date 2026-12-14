"""MCP JSON-RPC server (stdio + Streamable HTTP) for SynapseBridge UE5 plugin."""

from __future__ import annotations

import json
import sys
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

from synapse_ue_mcp import __version__
from synapse_ue_mcp.client import UEBridgeClient
from synapse_ue_mcp.offline_memory import OfflineMemoryStore, inspect_uproject_offline

SUPPORTED_PROTOCOLS = ("2025-03-26", "2024-11-05")


def _tool(name: str, description: str, properties: dict[str, Any], required: list[str] | None = None) -> dict[str, Any]:
    return {
        "name": name,
        "description": description,
        "inputSchema": {
            "type": "object",
            "properties": properties,
            "required": required or [],
        },
    }


TOOLS: list[dict[str, Any]] = [
    _tool(
        "ue_status",
        "Check live Unreal Editor connection (auto-discovers port/PID across instances) and project info.",
        {"forceReconnect": {"type": "boolean", "description": "Force endpoint re-discovery and reconnect."}},
    ),
    _tool(
        "blueprint_create",
        "Create a new Unreal Blueprint asset with optional parent class, EventGraph comment, compile, and save.",
        {
            "packagePath": {"type": "string", "description": "Content folder e.g. /Game/Blueprints"},
            "name": {"type": "string", "description": "Blueprint asset name e.g. BP_Door"},
            "parentClass": {"type": "string", "description": "Actor, Pawn, Character, ActorComponent, or class path"},
            "comment": {"type": "string", "description": "Initial EventGraph comment box text"},
            "save": {"type": "boolean"},
            "agent": {"type": "string", "description": "Agent name recorded in shared memory"},
        },
        required=["packagePath", "name"],
    ),
    _tool(
        "blueprint_inspect",
        "Deeply read everything inside a Blueprint: variables, SCS components, Ubergraph/Function/Macro/Delegate graphs, pins, defaults, comments, AND recursively unwrap collapsed graphs (UK2Node_Composite) and macro graphs (UK2Node_MacroInstance).",
        {
            "assetPath": {"type": "string", "description": "Blueprint path e.g. /Game/Blueprints/BP_Player"},
            "includeSubgraphs": {"type": "boolean", "default": True},
            "includeMacros": {"type": "boolean", "default": True},
            "maxDepth": {"type": "integer", "default": 8},
        },
        required=["assetPath"],
    ),
    _tool(
        "blueprint_modify",
        "Add Blueprint variables, components, nodes (CallFunction, Event, CustomEvent, VariableGet/Set, Branch, Sequence, Composite), pin defaults, pin connections, and UEdGraphNode_Comment boxes, then compile and optionally save.",
        {
            "assetPath": {"type": "string"},
            "graphName": {"type": "string", "description": "Defaults to main EventGraph if omitted"},
            "addVariables": {"type": "array", "items": {"type": "object"}},
            "addComponents": {"type": "array", "items": {"type": "object"}},
            "addNodes": {"type": "array", "items": {"type": "object"}},
            "setPinDefaults": {"type": "array", "items": {"type": "object"}},
            "connectPins": {"type": "array", "items": {"type": "object"}},
            "addComments": {"type": "array", "items": {"type": "object"}},
            "save": {"type": "boolean"},
            "agent": {"type": "string"},
        },
        required=["assetPath"],
    ),
    _tool(
        "anim_create_blueprint",
        "Create a new Animation Blueprint bound to a Skeleton or SkeletalMesh.",
        {
            "packagePath": {"type": "string"},
            "name": {"type": "string"},
            "skeletonPath": {"type": "string"},
            "skeletalMeshPath": {"type": "string"},
            "save": {"type": "boolean"},
            "agent": {"type": "string"},
        },
        required=["packagePath", "name"],
    ),
    _tool(
        "anim_inspect",
        "Inspect AnimBlueprint skeleton, AnimGraph, State Machines, States, Transitions, PoseSearch Motion Matching nodes, and collapsed graphs.",
        {
            "assetPath": {"type": "string"},
            "includeSubgraphs": {"type": "boolean", "default": True},
            "includeMacros": {"type": "boolean", "default": True},
            "maxDepth": {"type": "integer", "default": 8},
        },
        required=["assetPath"],
    ),
    _tool(
        "anim_add_state_machine",
        "Create an AnimGraph State Machine with named states, SequencePlayer animations, transition crossfades, comment boxes, and Root pose wiring.",
        {
            "assetPath": {"type": "string"},
            "stateMachineName": {"type": "string"},
            "states": {"type": "array", "items": {"type": "object"}},
            "transitions": {"type": "array", "items": {"type": "object"}},
            "wireToRoot": {"type": "boolean", "default": True},
            "comment": {"type": "string"},
            "save": {"type": "boolean"},
            "agent": {"type": "string"},
        },
        required=["assetPath"],
    ),
    _tool(
        "anim_setup_motion_matching",
        "Create/update UPoseSearchSchema & UPoseSearchDatabase, populate animation sequences/blendspaces, and wire Motion Matching + PoseHistoryCollector nodes into an AnimBlueprint with comments.",
        {
            "packagePath": {"type": "string"},
            "name": {"type": "string"},
            "skeletonPath": {"type": "string"},
            "schemaPath": {"type": "string"},
            "databasePath": {"type": "string"},
            "animationPaths": {"type": "array", "items": {"type": "string"}},
            "animBlueprintPath": {"type": "string"},
            "save": {"type": "boolean"},
            "agent": {"type": "string"},
        },
    ),
    _tool(
        "world_inspect",
        "Inspect active map/world data: World Partition/streaming levels, class summary counts, and actors with transforms, tags, components, lights, and meshes.",
        {
            "classFilter": {"type": "string"},
            "labelFilter": {"type": "string"},
            "tagFilter": {"type": "string"},
            "includeComponents": {"type": "boolean", "default": True},
            "offset": {"type": "integer", "default": 0},
            "limit": {"type": "integer", "default": 200},
        },
    ),
    _tool(
        "world_spawn_actor",
        "Spawn an actor in the active editor map with undo transaction support.",
        {
            "actorClass": {"type": "string"},
            "label": {"type": "string"},
            "folder": {"type": "string"},
            "location": {"type": "object"},
            "rotation": {"type": "object"},
            "scale": {"type": "object"},
            "staticMeshPath": {"type": "string"},
            "agent": {"type": "string"},
        },
        required=["actorClass"],
    ),
    _tool(
        "world_edit_actor",
        "Modify an actor's transform, label, folder, or tags on the current map.",
        {
            "actor": {"type": "string", "description": "Actor label, name, or path"},
            "location": {"type": "object"},
            "rotation": {"type": "object"},
            "scale": {"type": "object"},
            "newLabel": {"type": "string"},
            "folder": {"type": "string"},
            "tags": {"type": "array", "items": {"type": "string"}},
            "agent": {"type": "string"},
        },
        required=["actor"],
    ),
    _tool(
        "world_delete_actor",
        "Delete an actor from the active map with editor undo support.",
        {"actor": {"type": "string"}, "agent": {"type": "string"}},
        required=["actor"],
    ),
    _tool(
        "mesh_inspect_static",
        "Read StaticMesh bounds, LOD triangle/vertex stats, Nanite settings, LightMapResolution, collision trace flag, and material slots.",
        {"assetPath": {"type": "string"}},
        required=["assetPath"],
    ),
    _tool(
        "mesh_edit_static",
        "Edit StaticMesh Nanite enabled, LightMapResolution, collision trace flag, or material slots and rebuild mesh.",
        {
            "assetPath": {"type": "string"},
            "naniteEnabled": {"type": "boolean"},
            "lightMapResolution": {"type": "integer"},
            "collisionTraceFlag": {"type": "string"},
            "materials": {"type": "array", "items": {"type": "object"}},
            "agent": {"type": "string"},
        },
        required=["assetPath"],
    ),
    _tool(
        "mesh_inspect_skeletal",
        "Read SkeletalMesh skeleton, bone hierarchy, sockets, morph targets, physics asset, LODs, and material slots.",
        {"assetPath": {"type": "string"}},
        required=["assetPath"],
    ),
    _tool(
        "mesh_edit_skeletal",
        "Edit SkeletalMesh physics asset, add/update bone sockets, or assign material slots.",
        {
            "assetPath": {"type": "string"},
            "physicsAssetPath": {"type": "string"},
            "addSockets": {"type": "array", "items": {"type": "object"}},
            "materials": {"type": "array", "items": {"type": "object"}},
            "agent": {"type": "string"},
        },
        required=["assetPath"],
    ),
    _tool(
        "asset_search",
        "Search Unreal Asset Registry by package path, class filter, or asset name.",
        {
            "packagePath": {"type": "string", "default": "/Game"},
            "classFilter": {"type": "string"},
            "nameContains": {"type": "string"},
            "limit": {"type": "integer", "default": 100},
        },
    ),
    _tool(
        "asset_get_properties",
        "Read reflected Unreal UPROPERTY values on any asset or object.",
        {"objectPath": {"type": "string"}, "filter": {"type": "string"}},
        required=["objectPath"],
    ),
    _tool(
        "asset_set_property",
        "Set any Unreal UPROPERTY value via Unreal reflection with undo transaction support.",
        {
            "objectPath": {"type": "string"},
            "propertyName": {"type": "string"},
            "value": {"type": "string"},
            "agent": {"type": "string"},
        },
        required=["objectPath", "propertyName", "value"],
    ),
    _tool(
        "memory_read",
        "Read persistent cross-agent project memory (shared across Antigravity, Claude, ChatGPT, and Cursor; works offline too).",
        {},
    ),
    _tool(
        "memory_write",
        "Update persistent cross-agent memory with current agent, goal, completed/pending tasks, touched assets, decisions, and notes.",
        {
            "agent": {"type": "string", "description": "e.g. antigravity, claude, chatgpt, cursor"},
            "activeGoal": {"type": "string"},
            "summary": {"type": "string"},
            "completedTasks": {"type": "array", "items": {"type": "string"}},
            "pendingTasks": {"type": "array", "items": {"type": "string"}},
            "activeAssets": {"type": "array", "items": {"type": "string"}},
            "decisions": {"type": "array", "items": {"type": "string"}},
            "kvNotes": {"type": "object"},
            "merge": {"type": "boolean", "default": True},
        },
    ),
    _tool(
        "memory_search",
        "Search shared cross-agent project memory history, decisions, tasks, and touched assets.",
        {"query": {"type": "string"}},
    ),
    _tool(
        "memory_clear",
        "Clear project shared memory state.",
        {},
    ),
    _tool(
        "uproject_inspect",
        "Offline-safe .uproject and local Plugins/*.uplugin inspector (works even when Unreal Editor is closed).",
        {"projectDir": {"type": "string"}},
    ),
]

TOOL_RPC_MAP = {
    "blueprint_create": "blueprint.create",
    "blueprint_inspect": "blueprint.inspect",
    "blueprint_modify": "blueprint.modify",
    "anim_create_blueprint": "anim.create_blueprint",
    "anim_inspect": "anim.inspect",
    "anim_add_state_machine": "anim.add_state_machine",
    "anim_setup_motion_matching": "anim.setup_motion_matching",
    "world_inspect": "world.inspect",
    "world_spawn_actor": "world.spawn_actor",
    "world_edit_actor": "world.edit_actor",
    "world_delete_actor": "world.delete_actor",
    "mesh_inspect_static": "mesh.inspect_static",
    "mesh_edit_static": "mesh.edit_static",
    "mesh_inspect_skeletal": "mesh.inspect_skeletal",
    "mesh_edit_skeletal": "mesh.edit_skeletal",
    "asset_search": "asset.search",
    "asset_get_properties": "asset.get_properties",
    "asset_set_property": "asset.set_property",
}


class SynapseMcpApp:
    """Core MCP request handler shared between stdio and Streamable HTTP transports."""

    def __init__(self, client: UEBridgeClient, project_dir: Path | None = None) -> None:
        self.client = client
        self.project_dir = project_dir
        self.memory = OfflineMemoryStore(project_dir=project_dir)

    def _effective_project_dir(self, explicit_dir: str | None = None) -> Path | None:
        if explicit_dir:
            return Path(explicit_dir).resolve()
        if self.project_dir is not None:
            return self.project_dir
        ep, _ = self.client.discover_endpoint()
        if ep is not None and ep.project_dir:
            return Path(ep.project_dir)
        return None

    def call_tool(self, name: str, args: dict[str, Any]) -> dict[str, Any]:
        if name == "ue_status":
            force = bool(args.get("forceReconnect", False))
            ep, health = self.client.discover_endpoint(force_refresh=force)
            if ep is None or health is None:
                return {
                    "connected": False,
                    "message": "No running Unreal Editor with SynapseBridge found. Offline memory_* and uproject_inspect remain available.",
                }
            return {
                "connected": True,
                "endpoint": {"host": ep.host, "port": ep.port, "pid": ep.pid, "project": ep.project},
                "health": health,
            }

        if name == "uproject_inspect":
            return inspect_uproject_offline(self._effective_project_dir(args.get("projectDir")))

        if name in {"memory_read", "memory_write", "memory_search", "memory_clear"}:
            rpc_name = name.replace("_", ".", 1)
            try:
                return self.client.call(rpc_name, args)
            except ConnectionError:
                pdir = self._effective_project_dir()
                store = OfflineMemoryStore(pdir)
                if name == "memory_read":
                    return store.read()
                if name == "memory_write":
                    return store.write(args)
                if name == "memory_search":
                    return store.search(str(args.get("query") or ""))
                return store.clear()

        rpc_method = TOOL_RPC_MAP.get(name)
        if rpc_method is None:
            raise ValueError(f"Unknown tool: {name}")
        return self.client.call(rpc_method, args)

    def handle_jsonrpc(self, msg: dict[str, Any]) -> dict[str, Any] | None:
        req_id = msg.get("id")
        method = msg.get("method")
        params = msg.get("params") or {}

        # Notifications have no id and require no response
        if req_id is None and method in {"notifications/initialized", "notifications/cancelled"}:
            return None

        if not isinstance(method, str):
            return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32600, "message": "Invalid Request"}}

        try:
            if method == "initialize":
                requested_proto = str(params.get("protocolVersion") or SUPPORTED_PROTOCOLS[0])
                proto = requested_proto if requested_proto in SUPPORTED_PROTOCOLS else SUPPORTED_PROTOCOLS[0]
                return {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "protocolVersion": proto,
                        "capabilities": {
                            "tools": {"listChanged": False},
                            "resources": {"subscribe": False, "listChanged": False},
                        },
                        "serverInfo": {"name": "synapse-ue-mcp", "version": __version__},
                    },
                }

            if method == "ping":
                return {"jsonrpc": "2.0", "id": req_id, "result": {}}

            if method == "tools/list":
                return {"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}}

            if method == "tools/call":
                tool_name = str(params.get("name") or "")
                tool_args = params.get("arguments") or {}
                try:
                    data = self.call_tool(tool_name, dict(tool_args))
                    return {
                        "jsonrpc": "2.0",
                        "id": req_id,
                        "result": {
                            "content": [{"type": "text", "text": json.dumps(data, indent=2)}],
                            "isError": False,
                        },
                    }
                except Exception as exc:  # noqa: BLE001
                    return {
                        "jsonrpc": "2.0",
                        "id": req_id,
                        "result": {
                            "content": [{"type": "text", "text": f"Error: {exc}"}],
                            "isError": True,
                        },
                    }

            if method == "resources/list":
                return {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "resources": [
                            {
                                "uri": "synapse://memory",
                                "name": "SynapseBridge Shared Project Memory",
                                "description": "Persistent cross-agent project state, touched UE5 assets, decisions, and history.",
                                "mimeType": "application/json",
                            }
                        ]
                    },
                }

            if method == "resources/read":
                uri = str(params.get("uri") or "")
                if uri != "synapse://memory":
                    raise ValueError(f"Unknown resource URI: {uri}")
                data = self.call_tool("memory_read", {})
                return {
                    "jsonrpc": "2.0",
                    "id": req_id,
                    "result": {
                        "contents": [
                            {"uri": uri, "mimeType": "application/json", "text": json.dumps(data, indent=2)}
                        ]
                    },
                }

            return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32601, "message": f"Method not found: {method}"}}
        except Exception as exc:  # noqa: BLE001
            return {"jsonrpc": "2.0", "id": req_id, "error": {"code": -32603, "message": str(exc)}}


def serve_stdio(app: SynapseMcpApp) -> int:
    """Run line-delimited JSON-RPC 2.0 MCP transport on stdin/stdout."""
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except json.JSONDecodeError as exc:
            err = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": f"Parse error: {exc}"}}
            sys.stdout.write(json.dumps(err) + "\n")
            sys.stdout.flush()
            continue

        if not isinstance(msg, dict):
            continue
        resp = app.handle_jsonrpc(msg)
        if resp is not None:
            sys.stdout.write(json.dumps(resp) + "\n")
            sys.stdout.flush()
    return 0


def serve_http(
    app: SynapseMcpApp,
    *,
    host: str = "127.0.0.1",
    port: int = 8765,
    auth_token: str | None = None,
) -> ThreadingHTTPServer:
    """Create Streamable HTTP MCP server (/mcp) compatible with ChatGPT/Antigravity/remote MCP clients."""

    class McpHandler(BaseHTTPRequestHandler):
        def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
            return

        def _is_authorized(self) -> bool:
            if not auth_token:
                return True
            hdr = self.headers.get("Authorization", "")
            return hdr.strip() == f"Bearer {auth_token}"

        def _send_json(self, code: int, payload: dict[str, Any] | list[Any]) -> None:
            raw = json.dumps(payload).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self) -> None:  # noqa: N802
            if not self._is_authorized():
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "Unauthorized"})
                return
            ep, health = app.client.discover_endpoint()
            self._send_json(
                HTTPStatus.OK,
                {
                    "server": "synapse-ue-mcp",
                    "version": __version__,
                    "transport": "streamable-http",
                    "ueConnected": ep is not None and health is not None,
                },
            )

        def do_POST(self) -> None:  # noqa: N802
            if self.path.split("?", 1)[0] != "/mcp":
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "Use /mcp endpoint"})
                return
            if not self._is_authorized():
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "Unauthorized"})
                return

            length = int(self.headers.get("Content-Length") or "0")
            if length <= 0 or length > 8 * 1024 * 1024:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "Invalid Content-Length"})
                return
            raw = self.rfile.read(length)
            try:
                body = json.loads(raw.decode("utf-8"))
            except (UnicodeDecodeError, json.JSONDecodeError) as exc:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": f"Invalid JSON: {exc}"})
                return

            if isinstance(body, dict):
                resp = app.handle_jsonrpc(body)
                if resp is None:
                    self.send_response(HTTPStatus.ACCEPTED)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                else:
                    self._send_json(HTTPStatus.OK, resp)
            else:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "Expected JSON-RPC object"})

    return ThreadingHTTPServer((host, port), McpHandler)
