# synapse-ue-mcp

Zero-dependency MCP server (`stdio` + Streamable HTTP `/mcp`) with endpoint auto-discovery, exponential-backoff auto-reconnect, and persistent cross-agent project memory for Unreal Engine 5 (`SynapseBridge` `.uplugin`).

## Transports

- **Stdio (Antigravity, Claude Code, Claude Desktop, Cursor, VS Code):**
  ```bash
  synapse-ue-mcp --project "D:\MyUEProject"
  ```
- **Streamable HTTP (ChatGPT / remote MCP):**
  ```bash
  synapse-ue-mcp --http --host 127.0.0.1 --port 8765 --auth-token YOUR_TOKEN --project "D:\MyUEProject"
  ```
