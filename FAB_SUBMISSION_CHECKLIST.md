# Fab Submission Checklist for SynapseBridge

1. **Brand & Trademark Compliance**:
   - Uses original name `SynapseBridge` (does not begin with `Unreal`, `UE`, `Epic`, or `Fab`).
2. **Archive Structure (`SynapseBridge-0.1.0-Fab.zip`)**:
   - Archive contains `.uplugin` and plugin folders **directly at the root of the ZIP** (no extra wrapper directory, per Epic Fab code-plugin guidelines):
     - `SynapseBridge.uplugin` (`Type: Editor`, `PlatformAllowList: Win64/Mac/Linux`, `CreatedBy`, `DocsURL`, `SupportURL`)
     - `Source/SynapseBridge/` (`Build.cs`, `Public/`, `Private/`)
     - `Resources/Icon128.png` (128x128 RGBA PNG)
     - `Config/FilterPlugin.ini`
   - **Never include** `Binaries/`, `Intermediate/`, `Saved/`, or `.vs/` inside the ZIP uploaded to Fab.
3. **Copyright & Licensing**:
   - All `.h` and `.cpp` headers carry explicit copyright (`// Copyright (c) 2026 Rasmi Ranjan Sahoo. MIT License.`).
   - Zero third-party binary DLL dependencies.
4. **Pre-Submission Engine Verification (`RunUAT BuildPlugin`)**:
   ```powershell
   & "D:\UE\UE_5.7\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin -Plugin="R:\TEST\Npm package creation\SynapseBridge\SynapseBridge\SynapseBridge.uplugin" -Package="D:\BUILD\SynapseBridge_UE57" -TargetPlatforms=Win64 -Rocket
   ```
5. **Create Clean Fab ZIP (root-level `.uplugin`)**:
   ```powershell
   Compress-Archive -Path "R:\TEST\Npm package creation\SynapseBridge\SynapseBridge\*" -DestinationPath "D:\BUILD\SynapseBridge-0.1.0-Fab.zip" -Force
   ```
