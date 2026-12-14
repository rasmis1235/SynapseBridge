# Contributing to SynapseBridge

Thank you for helping improve **SynapseBridge** and **`synapse-ue-mcp`**!

## Prerequisites

- **Unreal Engine**: UE 5.7 or UE 5.8 (with Visual Studio C++ toolchain on Windows, Xcode on macOS, or Clang on Linux)
- **Python**: 3.10+ (for `synapse-ue-mcp` tests; zero third-party runtime dependencies)
- **Optional Linter**: [`cross-os-lint`](https://www.npmjs.com/package/cross-os-lint) for filename portability checks

## Development & Verification

### 1. MCP Server Unit Tests
```bash
cd mcp-server
python -m unittest discover -s tests -v
```

### 2. Compile & Package the UE5 Plugin (`RunUAT`)
```powershell
& "D:\UE\UE_5.7\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin `
  -Plugin="$PWD\SynapseBridge\SynapseBridge.uplugin" `
  -Package="D:\BUILD\SynapseBridge_UE57" `
  -TargetPlatforms=Win64 -Rocket
```

### 3. Pull Request Guidelines
- Never commit `Binaries/`, `Intermediate/`, `Saved/`, or `.vs/` artifacts inside `SynapseBridge/`.
- Keep `synapse-ue-mcp` free of external runtime dependencies (Python stdlib only).
- Ensure all `.h` / `.cpp` files start with the MIT copyright header (`// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.`).
- Verify `python -m unittest discover -s mcp-server/tests -v` passes before opening a PR.
