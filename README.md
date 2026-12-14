# SynapseBridge

Fab-ready Unreal Engine 5 C++ `.uplugin` + auto-reconnecting multi-agent MCP server (`synapse-ue-mcp`) + cross-agent plugins for **Antigravity**, **Claude**, **ChatGPT**, and **Cursor**.

## Capabilities

- **Deep Blueprint Inspection & Authoring**: Reads variables, components, Ubergraph/Function/Macro/Delegate graphs, pin defaults, connections, and **recursively unwraps collapsed subgraphs (`UK2Node_Composite`) and macro graphs (`UK2Node_MacroInstance`)**. Authors nodes, pins, variables, components, and auto-sized **`UEdGraphNode_Comment`** boxes with Undo support and compile diagnostics.
- **Animation Graphs & Motion Matching**: Creates `AnimBlueprint`s, builds AnimGraph State Machines (`UAnimStateNode`, `UAnimStateTransitionNode`, `SequencePlayer`), and configures Pose Search / Motion Matching (`UPoseSearchSchema`, `UPoseSearchDatabase`, `AnimGraphNode_MotionMatching`, `AnimGraphNode_PoseSearchHistoryCollector`) when `PoseSearch` is enabled.
- **Map / World Data Inspection & Editing**: Inspects active level & World Partition/streaming levels, actor summary counts, transforms, components, meshes, lights, and collision profiles; spawns/edits/deletes actors safely inside `FScopedTransaction` undo scopes.
- **Static & Skeletal Mesh Inspection & Editing**: Reads & edits Nanite settings, LightMapResolution, LOD stats, collision flags, material slots, skeleton bones, morph targets, physics assets, and sockets, plus generic `FProperty` reflection across Unreal assets.
- **Auto-Discovery & Auto-Reconnect**: Loopback server binds `39800..39832` cleanly across multiple open Unreal Editors (`Saved/SynapseBridge/endpoint.json` + global index) with per-session Bearer auth; `synapse-ue-mcp` reconnects automatically across restarts, crashes, and Live Coding reloads.
- **Persistent Cross-Agent Memory**: Stores project goals, completed/pending tasks, touched assets, architectural decisions, and agent handoffs in `Saved/SynapseBridge/memory.json` + `AGENT_MEMORY.md` so Antigravity, Claude, ChatGPT, and Cursor share live context (online or offline).

## Repository Layout

- `SynapseBridge/` — Clean Fab-ready Unreal Engine 5 C++ `.uplugin` (`Source/`, `Resources/Icon128.png`, `Config/FilterPlugin.ini`).
- `mcp-server/` — Zero-dependency `synapse-ue-mcp` Python package (`stdio` + Streamable HTTP `/mcp`).
- `agent-plugins/` — Ready-to-use plugin bundles for Antigravity, Claude Code/Desktop, ChatGPT HTTP MCP, and Cursor.
- `FAB_SUBMISSION_CHECKLIST.md` — Packaging steps for Epic Fab submission.

## Quick Start

1. Copy `SynapseBridge/` into `<YourUEProject>/Plugins/SynapseBridge/` and enable `SynapseBridge` in Unreal Editor.
2. Install and run the MCP bridge:
   ```bash
   pip install synapse-ue-mcp
   synapse-ue-mcp --project "D:\Path\To\YourUEProject"
   ```
3. Or run Streamable HTTP for ChatGPT / remote MCP clients:
   ```bash
   synapse-ue-mcp --http --host 127.0.0.1 --port 8765 --auth-token YOUR_TOKEN --project "D:\Path\To\YourUEProject"
   ```
