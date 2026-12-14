"""Auto-discovering and auto-reconnecting client for Unreal Engine SynapseBridge."""

from __future__ import annotations

import http.client
import json
import os
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Any


@dataclass(frozen=True)
class EndpointInfo:
    host: str
    port: int
    token: str
    pid: int
    project: str
    project_dir: str
    engine_version: str
    started_at: str
    source_file: str


def default_global_endpoints_dir() -> Path:
    if os.name == "nt":
        local = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
        return Path(local) / "SynapseBridge" / "endpoints"
    return Path.home() / ".config" / "SynapseBridge" / "endpoints"


def _load_endpoint_file(path: Path) -> EndpointInfo | None:
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        port = int(data["port"])
        if port <= 0 or port > 65535:
            return None
        host = str(data.get("host") or "127.0.0.1")
        if host not in {"127.0.0.1", "localhost", "::1"}:
            return None
        return EndpointInfo(
            host=host,
            port=port,
            token=str(data.get("token") or ""),
            pid=int(data.get("pid") or 0),
            project=str(data.get("project") or ""),
            project_dir=str(data.get("projectDir") or ""),
            engine_version=str(data.get("engineVersion") or ""),
            started_at=str(data.get("startedAt") or ""),
            source_file=str(path),
        )
    except (OSError, ValueError, KeyError, TypeError, json.JSONDecodeError):
        return None


class UEBridgeClient:
    """Resilient loopback HTTP client that re-discovers and reconnects across UE5 restarts."""

    def __init__(
        self,
        *,
        project_dir: Path | None = None,
        endpoint_file: Path | None = None,
        retry_delays: tuple[float, ...] = (0.3, 0.7, 1.5, 2.5),
        timeout_seconds: float = 15.0,
    ) -> None:
        self.project_dir = project_dir
        self.endpoint_file = endpoint_file
        self.retry_delays = retry_delays
        self.timeout_seconds = timeout_seconds
        self._cached: EndpointInfo | None = None

    def candidate_endpoint_files(self) -> list[Path]:
        files: list[Path] = []
        if self.endpoint_file is not None and self.endpoint_file.is_file():
            files.append(self.endpoint_file)
        if self.project_dir is not None:
            proj_ep = self.project_dir / "Saved" / "SynapseBridge" / "endpoint.json"
            if proj_ep.is_file() and proj_ep not in files:
                files.append(proj_ep)
        gdir = default_global_endpoints_dir()
        if gdir.is_dir():
            for p in sorted(gdir.glob("*.json"), key=lambda x: x.stat().st_mtime, reverse=True):
                if p not in files:
                    files.append(p)
        return files

    def check_health(self, ep: EndpointInfo) -> dict[str, Any] | None:
        url = f"http://{ep.host}:{ep.port}/synapse/health"
        req = urllib.request.Request(url, method="GET")
        try:
            with urllib.request.urlopen(req, timeout=4.0) as resp:
                if resp.status == 200:
                    payload = json.loads(resp.read().decode("utf-8"))
                    if isinstance(payload, dict) and payload.get("ok"):
                        if ep.pid and payload.get("pid") and int(payload["pid"]) != ep.pid:
                            return None
                        return payload
        except (OSError, urllib.error.URLError, http.client.HTTPException, json.JSONDecodeError, ValueError):
            return None
        return None

    def discover_endpoint(self, force_refresh: bool = False) -> tuple[EndpointInfo | None, dict[str, Any] | None]:
        if not force_refresh and self._cached is not None:
            health = self.check_health(self._cached)
            if health is not None:
                return self._cached, health
            self._cached = None

        for candidate in self.candidate_endpoint_files():
            ep = _load_endpoint_file(candidate)
            if ep is None:
                continue
            if self.project_dir is not None and ep.project_dir:
                try:
                    if Path(ep.project_dir).resolve() != self.project_dir.resolve() and len(self.candidate_endpoint_files()) > 1:
                        continue
                except OSError:
                    pass
            health = self.check_health(ep)
            if health is not None:
                self._cached = ep
                return ep, health

        return None, None

    def call(self, method: str, params: dict[str, Any] | None = None) -> dict[str, Any]:
        """Execute an RPC call with automatic endpoint re-discovery & reconnect backoff."""
        payload = json.dumps({"method": method, "params": params or {}}).encode("utf-8")
        last_error = "No running Unreal Editor with SynapseBridge found."

        attempts = (0.0,) + self.retry_delays
        for idx, delay in enumerate(attempts):
            if delay > 0:
                time.sleep(delay)

            ep, _ = self.discover_endpoint(force_refresh=(idx > 0))
            if ep is None:
                continue

            url = f"http://{ep.host}:{ep.port}/synapse/rpc"
            req = urllib.request.Request(
                url,
                data=payload,
                method="POST",
                headers={
                    "Content-Type": "application/json; charset=utf-8",
                    "Authorization": f"Bearer {ep.token}",
                },
            )
            try:
                with urllib.request.urlopen(req, timeout=self.timeout_seconds) as resp:
                    parsed = json.loads(resp.read().decode("utf-8"))
                    if parsed.get("ok"):
                        return dict(parsed.get("result") or {})
                    raise RuntimeError(str(parsed.get("error") or "Unknown UE RPC failure"))
            except urllib.error.HTTPError as exc:
                raw_err = exc.read().decode("utf-8", errors="replace")
                if exc.code in {401, 403, 502, 503}:
                    # Editor may have restarted with a new session token or port
                    self._cached = None
                    last_error = f"HTTP {exc.code}: {raw_err}"
                    continue
                try:
                    err_json = json.loads(raw_err)
                    raise RuntimeError(str(err_json.get("error") or raw_err)) from exc
                except json.JSONDecodeError:
                    raise RuntimeError(f"HTTP {exc.code}: {raw_err}") from exc
            except (OSError, urllib.error.URLError, http.client.HTTPException, json.JSONDecodeError) as exc:
                self._cached = None
                last_error = f"Connection lost ({exc}); auto-reconnect exhausted"

        raise ConnectionError(last_error)
