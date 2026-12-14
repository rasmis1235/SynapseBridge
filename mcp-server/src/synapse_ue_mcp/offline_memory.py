"""Offline persistent cross-agent memory and .uproject inspection fallback."""

from __future__ import annotations

import json
import os
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


def _utc_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def resolve_memory_dir(project_dir: Path | None) -> Path:
    """Return project Saved/SynapseBridge or user-local fallback memory folder."""
    if project_dir is not None:
        base = project_dir / "Saved" / "SynapseBridge"
    else:
        local = os.environ.get("LOCALAPPDATA") or str(Path.home() / ".config")
        base = Path(local) / "SynapseBridge"
    base.mkdir(parents=True, exist_ok=True)
    return base


class OfflineMemoryStore:
    """Reads/writes Saved/SynapseBridge/memory.json cleanly when Unreal Editor is closed."""

    def __init__(self, project_dir: Path | None = None) -> None:
        self.project_dir = project_dir

    def _paths(self) -> tuple[Path, Path]:
        d = resolve_memory_dir(self.project_dir)
        return d / "memory.json", d / "AGENT_MEMORY.md"

    def _load(self) -> dict[str, Any]:
        json_path, _ = self._paths()
        if json_path.is_file():
            try:
                data = json.loads(json_path.read_text(encoding="utf-8-sig"))
                if isinstance(data, dict):
                    return data
            except (OSError, json.JSONDecodeError):
                pass
        return {
            "project": self.project_dir.name if self.project_dir else "global",
            "engineVersion": "",
            "activeGoal": "",
            "lastAgent": "",
            "updatedAt": _utc_now(),
            "completedTasks": [],
            "pendingTasks": [],
            "activeAssets": [],
            "decisions": [],
            "history": [],
            "kvNotes": {},
        }

    def _save(self, root: dict[str, Any]) -> dict[str, Any]:
        json_path, md_path = self._paths()
        root["updatedAt"] = _utc_now()
        json_path.write_text(json.dumps(root, indent=2), encoding="utf-8")

        lines = [
            f"# SynapseBridge Shared Project Memory ({root.get('project', 'UE5')})",
            "",
            f"- **Updated (UTC):** {root.get('updatedAt', '')}",
            f"- **Last Agent:** {root.get('lastAgent', '')}",
            f"- **Active Goal:** {root.get('activeGoal', '')}",
            "",
        ]
        for key, heading in (
            ("completedTasks", "Completed Tasks"),
            ("pendingTasks", "Pending Tasks"),
            ("activeAssets", "Touched Assets"),
            ("decisions", "Architecture Decisions"),
        ):
            lines.append(f"## {heading}")
            items = root.get(key) or []
            if items:
                for it in items:
                    lines.append(f"- {it}")
            else:
                lines.append("- _None_")
            lines.append("")

        lines.append("## Recent Agent Handoff History")
        for entry in (root.get("history") or [])[-25:]:
            if isinstance(entry, dict):
                lines.append(
                    f"- [{entry.get('timestamp', '')}] **{entry.get('agent', '')}** "
                    f"`{entry.get('action', '')}`: {entry.get('summary', '')}"
                )
        md_path.write_text("\n".join(lines), encoding="utf-8")
        out = dict(root)
        out["memoryFile"] = str(json_path)
        out["markdownFile"] = str(md_path)
        return out

    def read(self) -> dict[str, Any]:
        json_path, md_path = self._paths()
        root = self._load()
        root["memoryFile"] = str(json_path)
        root["markdownFile"] = str(md_path)
        return root

    def write(self, params: dict[str, Any]) -> dict[str, Any]:
        root = self._load()
        if isinstance(params.get("agent"), str):
            root["lastAgent"] = params["agent"]
        if isinstance(params.get("activeGoal"), str):
            root["activeGoal"] = params["activeGoal"]

        merge = params.get("merge", True)
        for field in ("completedTasks", "pendingTasks", "activeAssets", "decisions"):
            incoming = params.get(field)
            if isinstance(incoming, list):
                base = list(root.get(field) or []) if merge else []
                seen = set(base)
                for item in incoming:
                    s = str(item)
                    if s not in seen:
                        seen.add(s)
                        base.append(s)
                root[field] = base

        if isinstance(params.get("kvNotes"), dict):
            notes = dict(root.get("kvNotes") or {}) if merge else {}
            notes.update(params["kvNotes"])
            root["kvNotes"] = notes

        summary = params.get("summary")
        if isinstance(summary, str) and summary.strip():
            hist = list(root.get("history") or [])
            hist.append(
                {
                    "timestamp": _utc_now(),
                    "agent": root.get("lastAgent", ""),
                    "action": "memory.write",
                    "summary": summary.strip(),
                }
            )
            root["history"] = hist[-200:]

        return self._save(root)

    def search(self, query: str) -> dict[str, Any]:
        root = self._load()
        q = query.lower()
        matches: list[dict[str, Any]] = []
        for section in ("completedTasks", "pendingTasks", "activeAssets", "decisions"):
            for item in root.get(section) or []:
                text = str(item)
                if not q or q in text.lower():
                    matches.append({"section": section, "text": text})
        for entry in root.get("history") or []:
            if isinstance(entry, dict):
                combined = f"{entry.get('action', '')} {entry.get('summary', '')}".lower()
                if not q or q in combined:
                    matches.append({"section": "history", "entry": entry})
        return {"query": query, "count": len(matches), "matches": matches}

    def clear(self) -> dict[str, Any]:
        json_path, _ = self._paths()
        if json_path.exists():
            json_path.unlink()
        return self._save(self._load())


def inspect_uproject_offline(project_dir: Path | None) -> dict[str, Any]:
    """Read .uproject metadata and local plugins cleanly without Editor running."""
    if project_dir is None or not project_dir.is_dir():
        raise FileNotFoundError("No UE project directory configured or found.")
    uprojects = sorted(project_dir.glob("*.uproject"))
    if not uprojects:
        raise FileNotFoundError(f"No .uproject file found in {project_dir}")
    uproj_path = uprojects[0]
    data = json.loads(uproj_path.read_text(encoding="utf-8-sig"))
    plugins_dir = project_dir / "Plugins"
    local_plugins = []
    if plugins_dir.is_dir():
        for up in sorted(plugins_dir.rglob("*.uplugin")):
            local_plugins.append(up.relative_to(project_dir).as_posix())
    return {
        "uprojectFile": str(uproj_path),
        "projectName": uproj_path.stem,
        "engineAssociation": data.get("EngineAssociation", ""),
        "modules": data.get("Modules", []),
        "plugins": data.get("Plugins", []),
        "localPlugins": local_plugins,
    }
