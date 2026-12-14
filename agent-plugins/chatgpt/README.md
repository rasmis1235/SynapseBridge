# Connecting ChatGPT / OpenAI MCP Clients

`synapse-ue-mcp` speaks **Streamable HTTP MCP** (`/mcp`) in addition to `stdio`:

```bash
synapse-ue-mcp --http --host 127.0.0.1 --port 8765 --auth-token YOUR_SECRET_TOKEN --project "D:\Path\To\UEProject"
```

- Endpoint URL: `http://127.0.0.1:8765/mcp` (or tunneled via HTTPS for ChatGPT Developer/MCP connectors).
- Header: `Authorization: Bearer YOUR_SECRET_TOKEN`
- Shared project memory lives in `<UEProject>/Saved/SynapseBridge/memory.json` and `<UEProject>/Saved/SynapseBridge/AGENT_MEMORY.md`, so ChatGPT, Antigravity, Claude, and Cursor all stay synchronized automatically.
