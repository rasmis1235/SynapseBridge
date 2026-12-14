# SynapseBridge Agent Operating Rules

1. **Always synchronize shared memory first**: At the start of work, call `memory_read` (or read `synapse://memory`) so you know what Antigravity, Claude, ChatGPT, or Cursor last modified, pending tasks, and architectural decisions.
2. **Always record handoffs**: After Blueprint, Animation Graph, World, or Mesh mutations, call `memory_write` with your `agent` name (`antigravity`, `claude`, `chatgpt`, or `cursor`), touched asset paths, and next pending steps.
3. **Inspect deeply before modifying Blueprints or AnimGraphs**: Use `blueprint_inspect` / `anim_inspect` (which recursively expand collapsed graphs and macros) before adding or rewiring nodes.
4. **Comment graphs clearly**: Every newly generated logic group, State Machine, or Motion Matching pipeline must include descriptive `UEdGraphNode_Comment` boxes explaining intent and execution flow.
5. **Reconnection resilience**: If the Unreal Editor restarts or runs Live Coding, `synapse-ue-mcp` auto-discovers the new port/token and retries; call `ue_status` with `forceReconnect: true` if switching active Editor instances.
