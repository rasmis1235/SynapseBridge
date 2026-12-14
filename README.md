# SynapseBridge

[![CI](https://github.com/rasmis1235/SynapseBridge/actions/workflows/ci.yml/badge.svg)](https://github.com/rasmis1235/SynapseBridge/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/rasmis1235/SynapseBridge)](https://github.com/rasmis1235/SynapseBridge/releases)
[![Unreal Engine](https://img.shields.io/badge/Unreal%20Engine-5.7%20%7C%205.8-0E1128?logo=unrealengine)](https://www.unrealengine.com/)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Fab-ready Unreal Engine 5 C++ `.uplugin` + auto-reconnecting multi-agent MCP server (`synapse-ue-mcp`) + cross-agent plugins for **Antigravity**, **Claude**, **ChatGPT**, and **Cursor**.

---

## Capabilities

- **Deep Blueprint Inspection & Authoring**: Reads variables, components, Ubergraph/Function/Macro/Delegate graphs, pin defaults, connections, and **recursively unwraps collapsed subgraphs (`UK2Node_Composite`) and macro graphs (`UK2Node_MacroInstance`)**. Authors nodes, pins, variables, components, and auto-sized **`UEdGraphNode_Comment`** boxes with Undo support and compile diagnostics.
- **Animation Graphs & Motion Matching**: Creates `AnimBlueprint`s, builds AnimGraph State Machines (`UAnimStateNode`, `UAnimStateTransitionNode`, `SequencePlayer`), and configures Pose Search / Motion Matching (`UPoseSearchSchema`, `UPoseSearchDatabase`, `AnimGraphNode_MotionMatching`, `AnimGraphNode_PoseSearchHistoryCollector`) when `PoseSearch` is enabled.
- **Map / World Data Inspection & Editing**: Inspects active level & World Partition/streaming levels, actor summary counts, transforms, components, meshes, lights, and collision profiles; spawns/edits/deletes actors safely inside `FScopedTransaction` undo scopes.
- **Static & Skeletal Mesh Inspection & Editing**: Reads & edits Nanite settings, LightMapResolution, LOD stats, collision flags, material slots, skeleton bones, morph targets, physics assets, and sockets, plus generic `FProperty` reflection across Unreal assets.
- **Auto-Discovery & Auto-Reconnect**: Loopback server binds `39800..39832` cleanly across multiple open Unreal Editors (`Saved/SynapseBridge/endpoint.json` + global index) with per-session Bearer auth; `synapse-ue-mcp` validates live PIDs and reconnects automatically across restarts, crashes, and Live Coding reloads.
- **Persistent Cross-Agent Memory**: Stores project goals, completed/pending tasks, touched assets, architectural decisions, and agent handoffs in `Saved/SynapseBridge/memory.json` + `AGENT_MEMORY.md` so Antigravity, Claude, ChatGPT, and Cursor share live context (online or offline).

## Repository Layout

- `SynapseBridge/` — Clean Fab-ready Unreal Engine 5 C++ `.uplugin` (`Source/`, `Resources/Icon128.png`, `Config/FilterPlugin.ini`).
- `mcp-server/` — Zero-dependency `synapse-ue-mcp` Python package (`stdio` + Streamable HTTP `/mcp`).
- `agent-plugins/` — Ready-to-use plugin bundles for Antigravity, Claude Code/Desktop, ChatGPT HTTP MCP, and Cursor.
- `FAB_SUBMISSION_CHECKLIST.md` — Packaging & verification steps for Epic Fab submission.

## Quick Start

### 1. Install the UE5 Plugin
Download `SynapseBridge-0.1.0-Fab.zip` from [GitHub Releases](https://github.com/rasmis1235/SynapseBridge/releases) (or copy the `SynapseBridge/` folder from this repo), extract into `<YourUEProject>/Plugins/SynapseBridge/`, and enable **SynapseBridge** in Unreal Editor (**Edit -> Plugins**).

### 2. Install & Run `synapse-ue-mcp`
Install from the release wheel (or `pip install synapse-ue-mcp` once published to PyPI):

```bash
pip install synapse-ue-mcp
synapse-ue-mcp --project "D:\Path\To\YourUEProject"
```

Or run in **Streamable HTTP** mode for ChatGPT / remote MCP connectors:

```bash
synapse-ue-mcp --http --host 127.0.0.1 --port 8765 --auth-token YOUR_TOKEN --project "D:\Path\To\YourUEProject"
```

### 3. Connect Your AI Agent
Pre-built configs live in `agent-plugins/`:
- **Antigravity**: `agent-plugins/antigravity/synapse-bridge/`
- **Claude Code / Desktop**: `agent-plugins/claude/mcp.json`
- **Cursor**: `agent-plugins/cursor/mcp.json`
- **ChatGPT**: `agent-plugins/chatgpt/README.md`

Example `stdio` MCP entry:
```json
{
  "mcpServers": {
    "synapse-ue": {
      "command": "synapse-ue-mcp",
      "args": ["--project", "D:\\Path\\To\\YourUEProject"]
    }
  }
}
```

## Contributing & Security

- See [CONTRIBUTING.md](CONTRIBUTING.md) for local test & `RunUAT BuildPlugin` steps.
- See [SECURITY.md](SECURITY.md) for loopback/token architecture and vulnerability reporting.
