# Security Policy

## Security Architecture

`SynapseBridge` is designed to keep Unreal Editor automation strictly local and authenticated:

- The UE5 Editor HTTP server binds exclusively to loopback (`127.0.0.1`) on ports `39800..39832`.
- Every `POST /synapse/rpc` request requires a per-session cryptographic Bearer token generated at Editor startup.
- Project discovery manifests are stored under `<Project>/Saved/SynapseBridge/endpoint.json` and `%LOCALAPPDATA%/SynapseBridge/endpoints/<pid>.json`.
- When running `synapse-ue-mcp --http`, always bind `--host 127.0.0.1` and supply a strong `--auth-token` if exposing locally to another desktop client.

## Reporting a Vulnerability

Please do **not** open a public GitHub issue for security vulnerabilities.
Instead, open a private security advisory via GitHub Security (`Security -> Advisories -> Report a vulnerability`) or contact the maintainer listed in `SynapseBridge.uplugin`.
