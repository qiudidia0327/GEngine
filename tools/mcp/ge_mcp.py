#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
GE MCP server - zero third-party dependencies (Python 3.8+ stdlib only).

Exposes the GEngine editor CLI / headless Lua bridge to MCP clients
(Qoder, Trae, WorkBuddy, Claude Desktop, ...) over newline-delimited
JSON-RPC 2.0 on stdio, or over Streamable HTTP (`--http [port]`,
default http://127.0.0.1:8765/mcp) for Doubao Work / 豆包工作 custom connectors.

Tools are intentionally coarse-grained so an AI can finish a common task
in one or two calls (create node + component + property, run Lua, export
a game, run tests, ...).

Default paths are derived from this script's own location:

  <engine>/tools/mcp/ge_mcp.py
      engine root / default project root = <engine>   (Path(__file__).resolve().parents[2])

GEEditor.exe / GERuntime.exe are auto-detected under build*/bin, build/*/Debug,
dist, builds and other nearby directories of the engine root.

Environment variables (optional, only override when explicitly set):
  GE_PROJECT_ROOT   override the default project/engine root
  GE_EDITOR_EXE     full path to GEEditor(.exe)
  GE_RUNTIME_EXE    full path to GERuntime(.exe)
  GE_MCP_TIMEOUT    per-command timeout in seconds (default 300)

Logs go to stderr; stdout is reserved for JSON-RPC only.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

SERVER_NAME = "ge-mcp"
SERVER_VERSION = "0.1.0"
PROTOCOL_VERSION = "2024-11-05"
MAX_OUTPUT_CHARS = 30000
MAX_LOG_TAIL = 20000

# ---- runtime status / activity protocol (GEngine 4.2.0 AI module) ----------
# <repoRoot>/logs/mcp_status/<pid>.json   one live server per process
# <repoRoot>/logs/mcp_activity.jsonl      append-only event stream (rotated at 5MB)
STATUS_DIR_NAME = "mcp_status"
ACTIVITY_FILE_NAME = "mcp_activity.jsonl"
STATUS_STALE_SECONDS = 30.0
ACTIVITY_MAX_BYTES = 5 * 1024 * 1024
ACTIVITY_SUMMARY_LIMIT = 1000
AI_TOOL_NAME_HINTS = ("ai", "ask_ai", "chat", "complete", "inline")

# ---------------------------------------------------------------------------
# Small helpers
# ---------------------------------------------------------------------------

def log(msg: str) -> None:
    try:
        sys.stderr.write("[%s] %s\n" % (SERVER_NAME, msg))
        sys.stderr.flush()
    except Exception:
        pass


def decode_bytes(data: bytes) -> str:
    if not data:
        return ""
    for enc in ("utf-8", "gb18030", "cp936", "latin-1"):
        try:
            return data.decode(enc)
        except UnicodeDecodeError:
            continue
    return data.decode("utf-8", errors="replace")


def truncate(text: str, limit: int = MAX_OUTPUT_CHARS) -> str:
    if len(text) <= limit:
        return text
    head = text[: limit // 2]
    tail = text[-limit // 2:]
    return head + "\n...[truncated %d chars]...\n" % (len(text) - limit) + tail


def _resolve_path(p: Path) -> Path:
    """Resolve symlinks/relative segments; never raise on missing paths."""
    try:
        return p.resolve()
    except OSError:
        return p.absolute()


def is_number(x) -> bool:
    return isinstance(x, (int, float)) and not isinstance(x, bool)


def as_list(value, length: int | None = None, name: str = "value") -> list:
    if not isinstance(value, list):
        raise ValueError("%s must be an array" % name)
    if length is not None and len(value) != length:
        raise ValueError("%s must have %d elements, got %d" % (name, length, len(value)))
    return value


def num_list(value, length: int, name: str) -> list:
    arr = as_list(value, length, name)
    for i, v in enumerate(arr):
        if not is_number(v):
            raise ValueError("%s[%d] must be a number" % (name, i))
    return [float(v) for v in arr]


# ---------------------------------------------------------------------------
# Runtime status files + activity event stream
# ---------------------------------------------------------------------------

def repo_root() -> Path:
    """Engine repository root: tools/mcp/ge_mcp.py -> parents[2]."""
    return _resolve_path(Path(__file__).resolve().parents[2])


def log_dir() -> Path:
    """Status/activity directory; GE_MCP_LOG_DIR overrides the default logs/."""
    env = os.environ.get("GE_MCP_LOG_DIR", "").strip()
    if env:
        return Path(env).expanduser()
    return repo_root() / "logs"


def status_dir() -> Path:
    return log_dir() / STATUS_DIR_NAME


def activity_path() -> Path:
    return log_dir() / ACTIVITY_FILE_NAME


def _is_ai_tool(name: str) -> bool:
    """Heuristic for AI-style tools (ai_ask / ask_ai / chat / complete / inline).

    ai_ask is the dedicated engine AI tool; the heuristic also keeps the
    activity stream future-proof for other AI-style tools added later.
    """
    n = (name or "").lower()
    return n in ("ai_ask", "ask_ai", "ai_chat", "chat") or any(h in n for h in AI_TOOL_NAME_HINTS)


def _prompt_summary(arguments: dict) -> str:
    if not isinstance(arguments, dict):
        return ""
    for key in ("prompt", "instruction", "query", "code", "text", "message", "input"):
        value = arguments.get(key)
        if isinstance(value, str) and value.strip():
            return value.strip()
    try:
        return json.dumps(arguments, ensure_ascii=False)
    except Exception:
        return str(arguments)


def _result_summary(result) -> str:
    if isinstance(result, dict):
        for key in ("reply", "content", "text", "answer", "result"):
            value = result.get(key)
            if isinstance(value, str) and value.strip():
                return value.strip()
        try:
            return json.dumps(result, ensure_ascii=False)
        except Exception:
            return str(result)
    return str(result)


def _args_summary(arguments: dict) -> str:
    try:
        text = json.dumps(arguments or {}, ensure_ascii=False)
    except Exception:
        text = str(arguments)
    return text[:300]


_activity_lock = threading.Lock()
_tls = threading.local()


def append_activity(kind: str, tool: str | None = None, ok: bool | None = None,
                    duration_ms: int | None = None, summary: str | None = None,
                    **extra) -> None:
    """Append one JSONL activity event. Never raises into the JSON-RPC path."""
    try:
        path = activity_path()
        path.parent.mkdir(parents=True, exist_ok=True)
        client = getattr(_tls, "client", None)
        if not client and _reporter is not None:
            client = _reporter.client
        record = {
            "ts": round(time.time(), 3),
            "pid": os.getpid(),
            "transport": _reporter.transport if _reporter is not None else "stdio",
            "client": client or "mcp-client",
            "kind": kind,
            "tool": tool,
            "ok": ok,
            "duration_ms": duration_ms,
            "summary": (summary or "")[:ACTIVITY_SUMMARY_LIMIT],
        }
        for key, value in extra.items():
            if value is not None:
                record[key] = value
        line = json.dumps(record, ensure_ascii=False)
        with _activity_lock:
            try:
                if path.is_file() and path.stat().st_size > ACTIVITY_MAX_BYTES:
                    backup = path.parent / (path.name + ".1")
                    if backup.exists():
                        backup.unlink()
                    path.rename(backup)
            except OSError:
                pass
            with open(path, "a", encoding="utf-8") as f:
                f.write(line + "\n")
    except Exception:
        pass


class McpStatusReporter:
    """Writes logs/mcp_status/<pid>.json with a 5s heartbeat; deletes it on exit."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.pid = os.getpid()
        self.transport = "stdio"
        self.host = ""
        self.port: int | None = None
        self.client = "mcp-client"
        self.project_root = ""
        self.started_at = time.time()
        self.last_heartbeat = time.time()
        self.call_count = 0
        self.last_call: dict | None = None
        self.version = SERVER_VERSION
        self._thread: threading.Thread | None = None
        self._stop = threading.Event()
        self._file: Path | None = None

    def start(self, transport: str, host: str = "", port: int | None = None,
              client: str = "mcp-client") -> None:
        self.transport = transport
        self.host = host or ""
        self.port = port
        self.client = client or "mcp-client"
        try:
            self.project_root = str(STATE.root) if STATE.root else str(repo_root())
        except Exception:
            self.project_root = str(repo_root())
        try:
            status_dir().mkdir(parents=True, exist_ok=True)
            self._file = status_dir() / ("%d.json" % self.pid)
        except OSError:
            self._file = None
        self._write()
        self._stop.clear()
        self._thread = threading.Thread(target=self._heartbeat_loop, daemon=True)
        self._thread.start()

    def set_client(self, client: str | None) -> None:
        if not client:
            return
        with self.lock:
            self.client = str(client)[:128]
        self._write()

    def update_call(self, tool: str, ok: bool, duration_ms: int) -> None:
        with self.lock:
            self.call_count += 1
            self.last_call = {
                "tool": tool,
                "ok": bool(ok),
                "ts": round(time.time(), 3),
                "duration_ms": int(duration_ms),
            }
            self.last_heartbeat = time.time()
        self._write()

    def _heartbeat_loop(self) -> None:
        while not self._stop.wait(5.0):
            with self.lock:
                self.last_heartbeat = time.time()
            self._write()

    def _write(self) -> None:
        if self._file is None:
            return
        try:
            with self.lock:
                data = {
                    "pid": self.pid,
                    "transport": self.transport,
                    "host": self.host,
                    "port": self.port,
                    "client": self.client,
                    "project_root": self.project_root,
                    "started_at": round(self.started_at, 3),
                    "last_heartbeat": round(self.last_heartbeat, 3),
                    "call_count": self.call_count,
                    "last_call": self.last_call,
                    "version": self.version,
                }
            tmp = str(self._file) + ".tmp"
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(data, f, ensure_ascii=False, indent=2)
            os.replace(tmp, self._file)
        except OSError:
            pass

    def stop(self) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=2.0)
        if self._file is not None:
            try:
                self._file.unlink()
            except OSError:
                pass


_reporter = McpStatusReporter()


def _pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    if os.name == "nt":
        try:
            import ctypes
            kernel32 = ctypes.windll.kernel32
            handle = kernel32.OpenProcess(0x1000, False, pid)  # QUERY_LIMITED_INFORMATION
            if handle:
                kernel32.CloseHandle(handle)
                return True
            return False
        except Exception:
            return True
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def _prune_dead_status_files() -> None:
    """Remove status snapshots whose process is already gone (e.g. force-killed servers)."""
    directory = status_dir()
    if not directory.is_dir():
        return
    for path in directory.glob("*.json"):
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
            pid = int(data.get("pid") or 0)
            if pid and pid != os.getpid() and not _pid_alive(pid):
                try:
                    path.unlink()
                except OSError:
                    pass
        except Exception:
            continue


def _http_health(port: int, timeout: float = 1.5) -> bool:
    try:
        import urllib.request
        with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=timeout) as resp:
            return resp.status == 200
    except Exception:
        return False


def cmd_status(as_json: bool) -> int:
    """Human-readable or JSON snapshot of live MCP servers + HTTP health."""
    _prune_dead_status_files()
    servers = []
    directory = status_dir()
    if directory.is_dir():
        for path in sorted(directory.glob("*.json")):
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
            except Exception:
                continue
            heartbeat = float(data.get("last_heartbeat") or 0.0)
            data["stale"] = (time.time() - heartbeat) > STATUS_STALE_SECONDS if heartbeat else True
            data["alive"] = _pid_alive(int(data.get("pid") or 0))
            if not data["alive"]:
                data["stale"] = True
            servers.append(data)

    http_port = None
    for server in servers:
        if server.get("transport") == "http" and server.get("port"):
            http_port = int(server["port"])
            break
    if http_port is None:
        try:
            http_port = int(os.environ.get("GE_MCP_HTTP_PORT", "8765"))
        except ValueError:
            http_port = 8765
    http_healthy = any(
        s.get("transport") == "http" and not s.get("stale") for s in servers
    ) and _http_health(http_port)

    if as_json:
        print(json.dumps({
            "servers": servers,
            "http": {"port": http_port, "healthy": http_healthy},
        }, ensure_ascii=False, indent=2))
        return 0

    print("GEngine MCP status (repo: %s)" % repo_root())
    if not servers:
        print("  no MCP server status files under %s" % directory)
    for server in servers:
        age = time.time() - float(server.get("last_heartbeat") or 0.0)
        state = "ALIVE" if (not server.get("stale") and server.get("alive", True)) else "STALE"
        last = server.get("last_call") or {}
        last_text = "-"
        if last:
            last_text = "%s %s %sms" % (
                last.get("tool"), "ok" if last.get("ok") else "FAIL", last.get("duration_ms"))
        print("  [%s] pid=%s transport=%s port=%s client=%s" % (
            state, server.get("pid"), server.get("transport"), server.get("port"),
            server.get("client")))
        print("         project=%s version=%s heartbeat=%.0fs ago calls=%s last=%s" % (
            server.get("project_root"), server.get("version"), age,
            server.get("call_count"), last_text))
    print("  http port %s healthy=%s" % (http_port, "yes" if http_healthy else "no"))
    return 0


def cmd_stop_http() -> int:
    """Best-effort stop of HTTP MCP servers recorded in the status directory."""
    stopped = 0
    directory = status_dir()
    if directory.is_dir():
        for path in directory.glob("*.json"):
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
            except Exception:
                continue
            if data.get("transport") != "http":
                continue
            pid = int(data.get("pid") or 0)
            if pid and _pid_alive(pid):
                if os.name == "nt":
                    subprocess.run(["taskkill", "/PID", str(pid), "/F", "/T"],
                                   capture_output=True)
                else:
                    try:
                        import signal
                        os.kill(pid, signal.SIGTERM)
                    except OSError:
                        pass
                stopped += 1
            try:
                path.unlink()
            except OSError:
                pass
    print("stopped %d http MCP server(s)" % stopped)
    return 0


# ---------------------------------------------------------------------------
# Project / engine discovery
# ---------------------------------------------------------------------------

class State:
    """Resolves project root and engine executables without hard-coded paths.

    The engine root is derived from this script's own location:
        <engine>/tools/mcp/ge_mcp.py  ->  <engine>
    Environment variables below are only used when explicitly set:
        GE_PROJECT_ROOT  override the default project/engine root
        GE_EDITOR_EXE    override auto-detected GEEditor(.exe)
        GE_RUNTIME_EXE   override auto-detected GERuntime(.exe)
    """

    def __init__(self) -> None:
        self.engine_root: Path = _resolve_path(Path(__file__).resolve().parents[2])
        self.root: Path | None = None
        self.root_source: str = ""
        self.editor: Path | None = None
        self.runtime: Path | None = None
        self._resolve_root()
        self._resolve_exes()

    # -- project root -------------------------------------------------------

    def _resolve_root(self) -> None:
        env = os.environ.get("GE_PROJECT_ROOT", "").strip()
        if env:
            p = _resolve_path(Path(env).expanduser())
            if p.is_dir():
                self.root = p
                self.root_source = "GE_PROJECT_ROOT"
                return
            log("warning: GE_PROJECT_ROOT is not a directory: %s "
                "(falling back to script location)" % env)
        # Default: the directory two levels above tools/mcp/ge_mcp.py.
        self.root = self.engine_root
        self.root_source = "script"

    # -- executable discovery ----------------------------------------------

    @staticmethod
    def _exe_names(stem: str):
        if os.name == "nt":
            return (stem + ".exe",)
        return (stem, stem + ".exe")

    def _explicit_exe(self, env_key: str, stem: str) -> Path | None:
        env = os.environ.get(env_key, "").strip()
        if not env:
            return None
        p = Path(env).expanduser()
        if p.is_file():
            return _resolve_path(p)
        if p.is_dir():
            for name in self._exe_names(stem):
                cand = p / name
                if cand.is_file():
                    return _resolve_path(cand)
        log("warning: %s does not point to a file: %s (auto-detecting instead)" % (env_key, env))
        return None

    def _search_exe(self, stem: str) -> Path | None:
        """Search build*/bin, build/*/Debug, dist/builds and bounded subdirs."""
        names = self._exe_names(stem)
        bases = []
        for base in (self.root, self.engine_root):
            if base is not None and base.is_dir():
                rb = _resolve_path(base)
                if rb not in bases:
                    bases.append(rb)
        found = []
        seen = set()

        def add(candidate: Path) -> None:
            try:
                rp = candidate.resolve()
            except OSError:
                return
            if rp in seen or not rp.is_file():
                return
            seen.add(rp)
            found.append(rp)

        # Fast, predictable locations first: build_agent/bin, build/bin, dist, ...
        rel_dirs = (
            "build_agent/bin", "build_agent/Debug", "build_agent/Release",
            "build/bin", "build/Debug", "build/Release", "build/RelWithDebInfo",
            "build_agent", "build", "bin", "dist", "dist/bin",
            "dist/x64/Release", "dist/Release",
        )
        for base in bases:
            for name in names:
                add(base / name)
            for rel in rel_dirs:
                for name in names:
                    add(base / rel / name)
            for pattern in ("build*", "build*/bin", "out/*", "builds/*", "dist/*"):
                try:
                    dirs = list(base.glob(pattern))
                except OSError:
                    continue
                for d in dirs:
                    if d.is_dir():
                        for name in names:
                            add(d / name)

        # Bounded recursive fallback (depth 4), covering nested build/packaging dirs.
        skip_dirs = {
            ".git", ".vs", ".vscode", ".idea", "node_modules", "__pycache__",
            "_tmp", ".mcp", "assets", "templates", "docs", "src", "tests",
            "third_party", ".toolchain", "logs", "saves",
        }
        for base in bases:
            base_depth = len(base.parts)
            for dirpath, dirnames, filenames in os.walk(str(base)):
                dirnames[:] = [
                    d for d in dirnames
                    if d not in skip_dirs and not d.startswith(".")
                ]
                depth = len(Path(dirpath).parts) - base_depth
                if depth >= 4:
                    dirnames[:] = []
                for name in names:
                    if name in filenames:
                        add(Path(dirpath) / name)

        if not found:
            return None

        def rank(p: Path):
            low = str(p).lower().replace("\\", "/")
            if re.search(r"/build[^/]*/(bin|debug|release|relwithdebinfo)/[^/]+$", low):
                pri = 0
            elif "/dist" in low or "/builds" in low or "/out/" in low:
                pri = 1
            else:
                pri = 2
            try:
                mtime = p.stat().st_mtime
            except OSError:
                mtime = 0.0
            return (pri, -mtime)

        found.sort(key=rank)
        return found[0]

    def _resolve_exes(self) -> None:
        self.editor = self._explicit_exe("GE_EDITOR_EXE", "GEEditor")
        if self.editor is None:
            self.editor = self._search_exe("GEEditor")

        self.runtime = self._explicit_exe("GE_RUNTIME_EXE", "GERuntime")
        if self.runtime is None and self.editor is not None:
            for name in self._exe_names("GERuntime"):
                cand = self.editor.parent / name
                if cand.is_file():
                    self.runtime = _resolve_path(cand)
                    break
        if self.runtime is None:
            self.runtime = self._search_exe("GERuntime")

    def require_root(self) -> Path:
        if self.root is None:
            raise RuntimeError(
                "No GEngine project root available. Set GE_PROJECT_ROOT, or "
                "call project_open with an absolute path."
            )
        return self.root

    def require_editor(self) -> Path:
        if self.editor is None or not self.editor.is_file():
            raise RuntimeError(
                "GEEditor executable not found next to tools/mcp/ge_mcp.py "
                "(searched build*/bin and packaging dirs). Build GEEditor first, "
                "or set GE_EDITOR_EXE to the full path of GEEditor.exe."
            )
        return self.editor

    def open_project(self, path: str) -> dict:
        if not path:
            raise ValueError("path is required")
        p = Path(path).expanduser()
        if not p.is_dir():
            raise ValueError("project directory does not exist: %s" % path)
        if not (p / "project.geproj").is_file():
            # Still allow opening a plain directory; tools that need the
            # project manifest will report the missing file.
            log("warning: no project.geproj under %s" % p)
        self.root = _resolve_path(p)
        self.root_source = "project_open"
        # Keep the root, only re-resolve editor/runtime (script location or env).
        self._resolve_exes()
        return self.project_info()

    def project_info(self) -> dict:
        root = self.root
        info = {
            "engine_root": str(self.engine_root),
            "project_root": str(root) if root else None,
            "root_source": self.root_source,
            "project_manifest": None,
            "editor_exe": str(self.editor) if self.editor else None,
            "runtime_exe": str(self.runtime) if self.runtime else None,
            "scenes": [],
        }
        if root is not None:
            manifest = root / "project.geproj"
            if manifest.is_file():
                try:
                    info["project_manifest"] = json.loads(decode_bytes(manifest.read_bytes()))
                except Exception as exc:
                    info["project_manifest_error"] = str(exc)
            try:
                for p in sorted(root.rglob("*.gescene")):
                    if any(
                        part in (".git", "dist", "_tmp", ".mcp") or part.startswith("build")
                        for part in p.relative_to(root).parts
                    ):
                        continue
                    info["scenes"].append(str(p.relative_to(root)).replace("\\", "/"))
                    if len(info["scenes"]) >= 200:
                        break
            except Exception:
                pass
        return info


STATE = State()

# ---------------------------------------------------------------------------
# Engine process invocation
# ---------------------------------------------------------------------------

def run_engine(args: list, timeout: int | None = None, cwd: Path | None = None) -> dict:
    editor = STATE.require_editor()
    if timeout is None:
        try:
            timeout = int(os.environ.get("GE_MCP_TIMEOUT", "300"))
        except ValueError:
            timeout = 300
    cmd = [str(editor)] + [str(a) for a in args]
    env = os.environ.copy()
    env.setdefault("PYTHONIOENCODING", "utf-8")
    env.setdefault("GE_NO_FOCUS", "1")
    start = time.time()
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(cwd) if cwd else (str(STATE.root) if STATE.root else None),
            capture_output=True,
            timeout=timeout,
            env=env,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        stdout = decode_bytes(proc.stdout)
        stderr = decode_bytes(proc.stderr)
        return {
            "ok": proc.returncode == 0,
            "exit_code": proc.returncode,
            "duration_ms": int((time.time() - start) * 1000),
            "stdout": truncate(stdout),
            "stderr": truncate(stderr),
            "command": " ".join(cmd),
            "timed_out": False,
        }
    except subprocess.TimeoutExpired as exc:
        out = decode_bytes(exc.stdout or b"")
        err = decode_bytes(exc.stderr or b"")
        return {
            "ok": False,
            "exit_code": -1,
            "duration_ms": int((time.time() - start) * 1000),
            "stdout": truncate(out),
            "stderr": truncate(err),
            "command": " ".join(cmd),
            "timed_out": True,
            "error": "command timed out after %ds" % timeout,
        }
    except FileNotFoundError as exc:
        return {"ok": False, "error": "executable not found: %s" % exc, "command": " ".join(cmd)}
    except Exception as exc:
        return {"ok": False, "error": str(exc), "command": " ".join(cmd)}


def extract_lua_result(result: dict) -> dict:
    """Parse GE_LUA_RESULT / GE_LUA_ERROR lines produced by --run-lua."""
    out = result.get("stdout", "") or ""
    parsed = {
        "ran": False,
        "ok": result.get("ok", False),
        "exit_code": result.get("exit_code"),
        "output": out,
        "error": None,
    }
    m = re.search(r"GE_LUA_RESULT\s+ok=(0|1)", out)
    if m:
        parsed["ran"] = True
        parsed["ok"] = m.group(1) == "1"
    err = re.search(r"GE_LUA_ERROR\s*(.*)", out)
    if err:
        parsed["error"] = err.group(1).strip()
    if not parsed["ok"] and not parsed["error"]:
        # Lua errors may be printed by the engine logger; keep stderr tail.
        tail = (result.get("stderr", "") or "").strip()
        if tail:
            parsed["error"] = tail[-2000:]
    return parsed


def run_lua_code(code: str, timeout: int = 300, load_scene: bool = False, frames: int = 0) -> dict:
    root = STATE.require_root()
    frames = max(0, int(frames or 0))
    fd, tmp_name = tempfile.mkstemp(prefix="ge_mcp_lua_", suffix=".lua", dir=str(root))
    os.close(fd)
    tmp = Path(tmp_name)
    try:
        # UTF-8 without BOM; PS/Windows editors often add a BOM which Lua rejects.
        tmp.write_text(code, encoding="utf-8", newline="\n")
        args = ["--project", str(root), "--headless", "--run-lua", str(tmp)]
        if load_scene or frames > 0:
            args.append("--with-scene")
        if frames > 0:
            args.extend(["--lua-frames", str(frames)])
        raw = run_engine(args, timeout=timeout, cwd=root)
        parsed = extract_lua_result(raw)
        parsed["script"] = str(tmp)
        parsed["load_scene"] = bool(load_scene or frames > 0)
        parsed["frames"] = frames
        parsed["duration_ms"] = raw.get("duration_ms")
        return parsed
    finally:
        try:
            tmp.unlink()
        except OSError:
            pass


# ---------------------------------------------------------------------------
# File / scene helpers
# ---------------------------------------------------------------------------

def safe_resolve(rel: str, must_exist: bool = False) -> Path:
    root = STATE.require_root()
    if not rel:
        raise ValueError("path must not be empty")
    p = Path(rel)
    if not p.is_absolute():
        p = root / p
    p = p.resolve()
    try:
        p.relative_to(root.resolve())
    except ValueError:
        raise ValueError("path escapes project root: %s" % rel)
    if must_exist and not p.exists():
        raise FileNotFoundError("file not found: %s" % rel)
    return p


def read_text_file(rel: str, max_bytes: int = 2_000_000) -> dict:
    p = safe_resolve(rel, must_exist=True)
    if p.is_dir():
        raise ValueError("path is a directory: %s" % rel)
    data = p.read_bytes()
    if len(data) > max_bytes:
        raise ValueError("file too large (%d bytes > %d)" % (len(data), max_bytes))
    text = decode_bytes(data)
    return {"path": rel.replace("\\", "/"), "bytes": len(data), "content": text}


def write_text_file(rel: str, content: str) -> dict:
    p = safe_resolve(rel)
    p.parent.mkdir(parents=True, exist_ok=True)
    tmp = p.with_suffix(p.suffix + ".tmp")
    tmp.write_text(content, encoding="utf-8", newline="\n")
    os.replace(tmp, p)
    return {"path": rel.replace("\\", "/"), "bytes": len(content.encode("utf-8")), "ok": True}


def load_scene(rel: str) -> tuple[Path, dict]:
    p = safe_resolve(rel, must_exist=True)
    if p.suffix.lower() != ".gescene":
        raise ValueError("scene file must end with .gescene")
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise ValueError("invalid scene JSON: %s" % exc)
    if not isinstance(data, dict) or not isinstance(data.get("root"), dict):
        raise ValueError("scene must contain a root node object")
    return p, data


def save_scene(p: Path, data: dict) -> dict:
    # Structural validation before touching disk.
    errors = validate_scene_tree(data)
    if errors:
        raise ValueError("scene validation failed:\n- " + "\n- ".join(errors))
    tmp = p.with_suffix(p.suffix + ".tmp")
    tmp.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n",
                   encoding="utf-8", newline="\n")
    os.replace(tmp, p)
    return {"path": str(p.relative_to(STATE.require_root())).replace("\\", "/"), "ok": True}


def validate_scene_tree(data: dict) -> list:
    errors = []
    seen_uids = set()

    def walk(node, path: str, depth: int):
        if not isinstance(node, dict):
            errors.append("%s: node must be an object" % path)
            return
        name = node.get("name")
        if not isinstance(name, str) or not name.strip():
            errors.append("%s: missing or empty name" % path)
        uid = node.get("uid")
        if isinstance(uid, str) and uid:
            if uid in seen_uids:
                errors.append("%s: duplicate uid %s" % (path, uid))
            seen_uids.add(uid)
        elif "uid" in node and uid is not None:
            errors.append("%s: uid must be a string" % path)
        tf = node.get("transform")
        if tf is not None:
            if not isinstance(tf, dict):
                errors.append("%s: transform must be an object" % path)
            else:
                for key in ("position", "rotation", "scale"):
                    val = tf.get(key)
                    if val is not None:
                        if not isinstance(val, list) or len(val) != 3 or not all(is_number(v) for v in val):
                            errors.append("%s: transform.%s must be 3 numbers" % (path, key))
        comps = node.get("components", [])
        if not isinstance(comps, list):
            errors.append("%s: components must be an array" % path)
        else:
            for i, comp in enumerate(comps):
                if not isinstance(comp, dict):
                    errors.append("%s: component[%d] must be an object" % (path, i))
                elif not isinstance(comp.get("type"), str) or not comp["type"].strip():
                    errors.append("%s: component[%d] missing type" % (path, i))
        children = node.get("children", [])
        if not isinstance(children, list):
            errors.append("%s: children must be an array" % path)
            return
        for i, child in enumerate(children):
            child_name = child.get("name") if isinstance(child, dict) else None
            child_path = "%s/%s" % (path, child_name or ("[%d]" % i))
            if depth < 64:
                walk(child, child_path, depth + 1)
            else:
                errors.append("%s: nesting too deep (>64)" % child_path)

    walk(data.get("root"), data.get("name") or "root", 0)
    return errors


def iter_nodes(node: dict, parent=None, path: str = ""):
    """Yield (node, parent, path)."""
    name = node.get("name") if isinstance(node, dict) else None
    cur = path + "/" + (name if isinstance(name, str) and name else "?")
    yield node, parent, cur
    for child in node.get("children", []) or []:
        if isinstance(child, dict):
            yield from iter_nodes(child, node, cur)


def find_node(data: dict, selector: str) -> tuple[dict, dict | None, str]:
    """Find by uid, then slash path, then exact name. Returns node,parent,path."""
    selector = (selector or "").strip()
    if not selector:
        raise ValueError("node selector (uid, path or name) is required")
    matches = []
    for node, parent, path in iter_nodes(data["root"]):
        uid = node.get("uid")
        if isinstance(uid, str) and uid == selector:
            return node, parent, path
        if path == "/" + selector or path.lstrip("/") == selector:
            matches.append((node, parent, path))
    if len(matches) == 1:
        return matches[0]
    if len(matches) > 1:
        raise ValueError("path %s matches %d nodes; use uid for a unique target" % (selector, len(matches)))
    # Name fallback (first match).
    for node, parent, path in iter_nodes(data["root"]):
        if node.get("name") == selector:
            return node, parent, path
    raise FileNotFoundError("node not found: %s" % selector)


def node_summary(node: dict, path: str) -> dict:
    return {
        "name": node.get("name"),
        "kind": node.get("kind", "Node"),
        "uid": node.get("uid"),
        "active": node.get("active", True),
        "path": path.lstrip("/"),
        "transform": node.get("transform"),
        "component_types": [c.get("type") for c in node.get("components", []) if isinstance(c, dict)],
        "child_count": len(node.get("children", []) or []),
    }


def new_uid() -> str:
    return str(uuid.uuid4())


def default_transform() -> dict:
    return {
        "position": [0.0, 0.0, 0.0],
        "rotation": [0.0, 0.0, 0.0],
        "scale": [1.0, 1.0, 1.0],
    }


def merge_transform(current: dict | None, patch: dict) -> dict:
    base = default_transform()
    if isinstance(current, dict):
        for k in ("position", "rotation", "scale"):
            if isinstance(current.get(k), list):
                base[k] = [float(v) for v in current[k]]
    for key in ("position", "rotation", "scale"):
        if key in patch and patch[key] is not None:
            base[key] = num_list(patch[key], 3, "transform." + key)
    return base


def set_nested(obj: dict, dotted: str, value):
    parts = dotted.split(".")
    cur = obj
    for part in parts[:-1]:
        if part not in cur or not isinstance(cur[part], dict):
            cur[part] = {}
        cur = cur[part]
    cur[parts[-1]] = value


# ---------------------------------------------------------------------------
# Tool implementations
# ---------------------------------------------------------------------------

def tool_engine_info(args: dict) -> dict:
    root = STATE.root
    info = STATE.project_info()
    info["python"] = sys.version.split()[0]
    info["python_exe"] = sys.executable
    info["server"] = SERVER_NAME + " " + SERVER_VERSION
    # Best-effort engine version from GEEditor.exe --version.
    if STATE.editor is not None:
        ver = run_engine(["--version"], timeout=30, cwd=root)
        if ver.get("ok"):
            out = (ver.get("stdout") or "").strip()
            info["engine_version_output"] = out[:500]
            m = re.search(r"v?(\d+\.\d+(?:\.\d+)?)", out)
            if m:
                info["engine_version"] = m.group(1)
    return info


def tool_project_open(args: dict) -> dict:
    return STATE.open_project(args.get("path", ""))


def tool_project_get(args: dict) -> dict:
    return STATE.project_info()


def tool_scene_list(args: dict) -> dict:
    info = STATE.project_info()
    return {"scenes": info["scenes"]}


def tool_scene_read(args: dict) -> dict:
    rel = args.get("path", "")
    p, data = load_scene(rel)
    summary = []
    for node, parent, path in iter_nodes(data["root"]):
        summary.append(node_summary(node, path))
    return {
        "path": rel.replace("\\", "/"),
        "name": data.get("name"),
        "format_version": data.get("format_version"),
        "node_count": len(summary),
        "nodes": summary,
        "raw": data,
    }


def tool_node_find(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, parent, path = find_node(data, args.get("selector", ""))
    return {
        "path": path.lstrip("/"),
        "parent": parent.get("name") if parent else None,
        "node": node,
    }


def tool_node_create(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    parent_selector = args.get("parent")
    if parent_selector:
        parent, _, _ = find_node(data, parent_selector)
    else:
        parent = data["root"]
    name = (args.get("name") or "").strip()
    if not name:
        raise ValueError("name is required")
    if any(c.get("name") == name for c in parent.get("children", []) if isinstance(c, dict)):
        # Duplicate names are allowed by the engine, but warn the AI.
        warning = "sibling with same name already exists: %s" % name
    else:
        warning = None
    node = {
        "name": name,
        "kind": args.get("kind") or "Node",
        "uid": args.get("uid") or new_uid(),
        "active": bool(args.get("active", True)),
        "transform": merge_transform(None, args.get("transform") or {}),
        "components": [],
        "children": [],
    }
    comps = args.get("components")
    if comps is not None:
        if not isinstance(comps, list):
            raise ValueError("components must be an array")
        for c in comps:
            if not isinstance(c, dict) or not isinstance(c.get("type"), str) or not c["type"].strip():
                raise ValueError("each component needs a string 'type'")
            node["components"].append(c)
    parent.setdefault("children", []).append(node)
    save_scene(p, data)
    return {"ok": True, "path": name, "uid": node["uid"], "warning": warning,
            "message": "node created and scene saved"}


def tool_node_delete(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, parent, path = find_node(data, args.get("selector", ""))
    if parent is None:
        raise ValueError("cannot delete the scene root")
    parent["children"] = [c for c in parent.get("children", []) if c is not node]
    save_scene(p, data)
    return {"ok": True, "deleted": path.lstrip("/"), "message": "node deleted and scene saved"}


def tool_node_rename(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, _, path = find_node(data, args.get("selector", ""))
    new_name = (args.get("name") or "").strip()
    if not new_name:
        raise ValueError("new name is required")
    old = node.get("name")
    node["name"] = new_name
    save_scene(p, data)
    return {"ok": True, "old_name": old, "name": new_name, "path": path.lstrip("/")}


def tool_node_set_transform(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, _, path = find_node(data, args.get("selector", ""))
    patch = {}
    for key in ("position", "rotation", "scale"):
        if args.get(key) is not None:
            patch[key] = args[key]
    if not patch:
        raise ValueError("provide at least one of position/rotation/scale (3-number arrays)")
    node["transform"] = merge_transform(node.get("transform"), patch)
    save_scene(p, data)
    return {"ok": True, "path": path.lstrip("/"), "transform": node["transform"]}


def _find_component(node: dict, component_type: str, index: int = 0) -> dict:
    matches = [c for c in node.get("components", []) if isinstance(c, dict) and c.get("type") == component_type]
    if not matches:
        raise FileNotFoundError("component %s not found on node" % component_type)
    if index < 0 or index >= len(matches):
        raise ValueError("component index %d out of range (0..%d)" % (index, len(matches) - 1))
    return matches[index]


def tool_component_add(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, _, path = find_node(data, args.get("selector", ""))
    ctype = (args.get("type") or "").strip()
    if not ctype:
        raise ValueError("component type is required, e.g. SpriteComponent")
    comp = {"type": ctype}
    props = args.get("properties") or {}
    if not isinstance(props, dict):
        raise ValueError("properties must be an object")
    comp.update(props)
    node.setdefault("components", []).append(comp)
    save_scene(p, data)
    return {"ok": True, "path": path.lstrip("/"), "component": comp}


def tool_component_set_property(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, _, path = find_node(data, args.get("selector", ""))
    ctype = (args.get("type") or "").strip()
    if not ctype:
        raise ValueError("component type is required")
    comp = _find_component(node, ctype, int(args.get("index", 0) or 0))
    prop = (args.get("property") or "").strip()
    if not prop:
        raise ValueError("property name (dotted path supported) is required")
    if "value" not in args:
        raise ValueError("value is required")
    set_nested(comp, prop, args["value"])
    save_scene(p, data)
    return {"ok": True, "path": path.lstrip("/"), "type": ctype, "property": prop, "component": comp}


def tool_component_remove(args: dict) -> dict:
    rel = args.get("scene", "")
    p, data = load_scene(rel)
    node, _, path = find_node(data, args.get("selector", ""))
    ctype = (args.get("type") or "").strip()
    if not ctype:
        raise ValueError("component type is required")
    index = int(args.get("index", 0) or 0)
    comps = node.get("components", [])
    matches = [i for i, c in enumerate(comps) if isinstance(c, dict) and c.get("type") == ctype]
    if not matches:
        raise FileNotFoundError("component %s not found" % ctype)
    if index >= len(matches):
        raise ValueError("index %d out of range" % index)
    removed = comps.pop(matches[index])
    save_scene(p, data)
    return {"ok": True, "path": path.lstrip("/"), "removed": removed}


def tool_file_read(args: dict) -> dict:
    return read_text_file(args.get("path", ""))


def tool_file_write(args: dict) -> dict:
    return write_text_file(args.get("path", ""), args.get("content", ""))


def tool_asset_list(args: dict) -> dict:
    root = STATE.require_root()
    sub = args.get("path") or "assets"
    base = safe_resolve(sub)
    if not base.is_dir():
        raise FileNotFoundError("directory not found: %s" % sub)
    pattern = args.get("pattern") or "**/*"
    items = []
    for p in sorted(base.glob(pattern)):
        if not p.is_file():
            continue
        if any(part in (".git", "build_agent", "dist", "_tmp", ".mcp") for part in p.parts):
            continue
        try:
            rel = p.relative_to(root).as_posix()
        except ValueError:
            rel = str(p)
        items.append({"path": rel, "bytes": p.stat().st_size})
        if len(items) >= 500:
            break
    return {"count": len(items), "items": items}


def tool_lua_eval(args: dict) -> dict:
    code = args.get("code")
    file_path = args.get("file_path")
    if code and file_path:
        raise ValueError("provide either code or file_path, not both")
    if file_path:
        p = safe_resolve(file_path, must_exist=True)
        code = p.read_text(encoding="utf-8")
    if not code or not code.strip():
        raise ValueError("Lua code is empty")
    frames = int(args.get("frames", 0) or 0)
    if frames < 0 or frames > 36000:
        raise ValueError("frames must be between 0 and 36000")
    return run_lua_code(
        code,
        timeout=int(args.get("timeout", 300) or 300),
        load_scene=bool(args.get("load_scene", False)),
        frames=frames,
    )


def tool_run_tests(args: dict) -> dict:
    root = STATE.require_root()
    flt = (args.get("filter") or "").strip()
    cmd_args = ["--project", str(root), "--headless", "--run-tests"]
    if flt:
        cmd_args.append(flt)
    result = run_engine(cmd_args, timeout=int(args.get("timeout", 600) or 600), cwd=root)
    out = result.get("stdout", "") or ""
    summary = {}
    # Prefer the final machine-readable summary line. The broad regex below can
    # otherwise match unrelated numbers in later JSON/log output.
    m = re.search(
        r"\[SUMMARY\][^\n]*?total=(\d+)\s+passed=(\d+)\s+failed=(\d+)",
        out,
        re.IGNORECASE,
    )
    if m:
        summary = {
            "total": int(m.group(1)),
            "passed": int(m.group(2)),
            "failed": int(m.group(3)),
        }
    else:
        m2 = re.search(r"passed[^\d]*(\d+).*?failed[^\d]*(\d+)", out, re.IGNORECASE | re.DOTALL)
        if m2:
            summary = {"passed": int(m2.group(1)), "failed": int(m2.group(2))}
    result["summary"] = summary
    result["ok"] = result.get("ok") and (summary.get("failed", 0) == 0 if summary else True)
    return result


def tool_run_smoke(args: dict) -> dict:
    root = STATE.require_root()
    cmd_args = ["--project", str(root), "--headless", "--smoke"]
    result = run_engine(cmd_args, timeout=int(args.get("timeout", 300) or 300), cwd=root)
    out = result.get("stdout", "") or ""
    result["smoke_pass"] = "SMOKE PASS" in out
    result["ok"] = result.get("ok") and result["smoke_pass"]
    return result


def _extract_last_json_object(text: str):
    """Extract the last balanced {...} JSON object (BuildResult printed after logs)."""
    start = -1
    depth = 0
    in_str = False
    esc = False
    for i, ch in enumerate(text):
        if in_str:
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == '"':
                in_str = False
            continue
        if ch == '"':
            in_str = True
        elif ch == "{":
            if depth == 0:
                start = i
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0 and start >= 0:
                candidate = text[start:i + 1]
                try:
                    return json.loads(candidate)
                except json.JSONDecodeError:
                    start = -1
                    depth = 0
    return None


def tool_export_game(args: dict) -> dict:
    root = STATE.require_root()
    manifest = {}
    mp = root / "project.geproj"
    if mp.is_file():
        try:
            manifest = json.loads(mp.read_text(encoding="utf-8"))
        except Exception:
            manifest = {}

    name = (args.get("name") or manifest.get("name") or "").strip()
    if not name:
        raise ValueError("name is required (no project.geproj name and none provided)")
    start_scene = (args.get("start_scene") or manifest.get("start_scene") or "").strip()
    if not start_scene:
        scenes = STATE.project_info().get("scenes", [])
        if scenes:
            start_scene = scenes[0]
    if not start_scene:
        raise ValueError("start_scene is required")
    output_dir = (args.get("output_dir") or ("dist/" + re.sub(r"[^\w.-]", "_", name))).strip()
    executable_name = (args.get("executable_name") or "").strip() or re.sub(r"[^\w.-]", "_", name)
    if re.search(r"[\\/]", executable_name) or executable_name in (".", ".."):
        raise ValueError("executable_name must not contain path separators")

    config = {
        "format_version": 1,
        "name": name,
        "start_scene": start_scene,
        "output_dir": output_dir,
        "executable_name": executable_name,
        "verify_run": bool(args.get("verify_run", True)),
        "compress_pak": bool(args.get("compress_pak", True)),
        "hide_console": bool(args.get("hide_console", False)),
    }
    config_rel = args.get("config_path") or ".mcp/export.gebuild"
    config_path = safe_resolve(config_rel)
    config_path.parent.mkdir(parents=True, exist_ok=True)
    config_path.write_text(json.dumps(config, ensure_ascii=False, indent=2) + "\n",
                           encoding="utf-8", newline="\n")

    result = run_engine(
        ["--project", str(root), "--export", str(config_path)],
        timeout=int(args.get("timeout", 900) or 900),
        cwd=root,
    )
    parsed = _extract_last_json_object(result.get("stdout", "") or "")
    if parsed is not None:
        result["build_result"] = parsed
        result["ok"] = bool(parsed.get("ok", result.get("ok")))
    result["config"] = config
    result["config_path"] = config_path.relative_to(root).as_posix()
    result["hide_console_note"] = (
        "hide_console only patches the copied game executable's PE subsystem; "
        "the development runtime is never modified." if config["hide_console"] else None
    )
    return result


def tool_read_logs(args: dict) -> dict:
    root = STATE.require_root()
    log_dir = root / "logs"
    if not log_dir.is_dir():
        # Fall back to the engine root logs (derived from the script location).
        log_dir = STATE.engine_root / "logs"
    if not log_dir.is_dir():
        return {"logs": [], "message": "no logs directory found"}
    files = sorted(log_dir.glob("*.log"), key=lambda p: p.stat().st_mtime, reverse=True)
    if not files:
        return {"logs": [], "message": "no .log files"}
    target = files[0]
    if args.get("file"):
        target = safe_resolve(args["file"], must_exist=True)
    tail_lines = int(args.get("tail", 200) or 200)
    lines = target.read_text(encoding="utf-8", errors="replace").splitlines()
    tail = lines[-tail_lines:]
    try:
        rel_file = target.relative_to(root).as_posix()
    except ValueError:
        rel_file = str(target)
    return {
        "file": rel_file,
        "total_lines": len(lines),
        "tail_lines": len(tail),
        "content": truncate("\n".join(tail), MAX_LOG_TAIL),
    }


# ---------------------------------------------------------------------------
# ai_ask: ask the engine built-in AI assistant (offline mock or OpenAI-compatible)
# ---------------------------------------------------------------------------

def _load_ai_config() -> tuple[dict | None, Path | None]:
    """Load ai_config.local.json from the active project root, then engine root."""
    candidates: list[Path] = []
    try:
        if STATE.root is not None:
            candidates.append(Path(STATE.root) / "ai_config.local.json")
    except Exception:
        pass
    candidates.append(repo_root() / "ai_config.local.json")
    seen: set[str] = set()
    for path in candidates:
        try:
            key = str(path.resolve())
        except Exception:
            key = str(path)
        if key in seen:
            continue
        seen.add(key)
        if path.is_file():
            try:
                data = json.loads(path.read_text(encoding="utf-8"))
                if isinstance(data, dict):
                    return data, path
            except Exception:
                continue
    return None, None


def _resolve_ai_provider(cfg: dict | None) -> tuple[dict | None, str]:
    """Return (active provider dict, active id). Missing config -> mock."""
    if not cfg:
        return None, "mock"
    providers = cfg.get("providers")
    if not isinstance(providers, list):
        providers = []
    active_id = str(cfg.get("active_provider") or "").strip()
    active = None
    for p in providers:
        if isinstance(p, dict) and str(p.get("id") or "") == active_id:
            active = p
            break
    if active is None:
        active = next((p for p in providers if isinstance(p, dict)), None)
        active_id = str(active.get("id") or "mock") if active else "mock"
    return active, active_id or "mock"


def _ai_resolve_api_key(provider: dict) -> str:
    env_name = str(provider.get("api_key_env") or "").strip()
    if env_name:
        key = os.environ.get(env_name, "").strip()
        if key:
            return key
    return str(provider.get("api_key") or "").strip()


def _mock_ai_reply(prompt: str, system: str, context: str) -> str:
    short = prompt.strip().replace("\n", " ")
    if len(short) > 120:
        short = short[:120] + "…"
    lines = ["[Mock AI] 收到：" + short]
    if system.strip():
        lines.append("（system 提示已接收；离线 Mock 不调用真实模型）")
    if context.strip():
        lines.append("（context 已接收 %d 字符；离线 Mock 不调用真实模型）" % len(context))
    lines.append("当前为离线模拟模式：在 ai_config.local.json 配置 type=openai_compat 的 provider、"
                 "base_url 与 api_key（或 api_key_env）后即可调用真实模型。")
    return "\n".join(lines)


def tool_ai_ask(args: dict) -> dict:
    prompt = str(args.get("prompt") or "").strip()
    if not prompt:
        return {"ok": False, "reply": "", "error": "missing required argument: prompt",
                "provider": "none", "model": "", "offline": True}
    system = str(args.get("system") or "")
    context = str(args.get("context") or "")

    cfg, cfg_path = _load_ai_config()
    provider, active_id = _resolve_ai_provider(cfg)
    ptype = str((provider or {}).get("type") or "mock").strip().lower()
    model = str((provider or {}).get("model") or "").strip()
    base_url = str((provider or {}).get("base_url") or "").strip().rstrip("/")
    api_key = _ai_resolve_api_key(provider or {})
    try:
        timeout = int(cfg.get("request_timeout_sec") or 60) if cfg else 60
    except Exception:
        timeout = 60

    # Mock provider, unknown type, or an OpenAI-compatible provider without a key -> offline.
    use_remote = ptype in ("openai_compat", "openai", "openai-compatible") and bool(base_url) and bool(api_key)
    if not use_remote:
        reply = _mock_ai_reply(prompt, system, context)
        return {"ok": True, "reply": reply, "provider": active_id or "mock",
                "model": model or "mock", "offline": True,
                "config_path": str(cfg_path) if cfg_path else ""}

    messages: list[dict] = []
    if system.strip():
        messages.append({"role": "system", "content": system})
    if context.strip():
        messages.append({"role": "system", "content": "Context:\n" + context})
    messages.append({"role": "user", "content": prompt})
    payload = {
        "model": model or "gpt-4o-mini",
        "messages": messages,
        "temperature": 0.7,
    }
    url = base_url + "/chat/completions"
    req = urllib.request.Request(
        url,
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json", "Authorization": "Bearer " + api_key},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            raw = resp.read().decode("utf-8", "replace")
        data = json.loads(raw)
        reply = ""
        choices = data.get("choices") if isinstance(data, dict) else None
        if isinstance(choices, list) and choices:
            first = choices[0]
            msg = first.get("message") if isinstance(first, dict) else None
            if isinstance(msg, dict):
                reply = str(msg.get("content") or "")
        if not reply:
            reply = json.dumps(data, ensure_ascii=False)[:4000]
        return {"ok": True, "reply": reply, "provider": active_id, "model": model,
                "offline": False, "config_path": str(cfg_path) if cfg_path else ""}
    except Exception as exc:
        # Friendly structured error: never raise into the JSON-RPC path.
        friendly = "AI 调用失败（%s）：%s" % (type(exc).__name__, str(exc)[:300])
        return {"ok": False, "reply": friendly, "error": str(exc)[:500],
                "provider": active_id, "model": model, "offline": False,
                "config_path": str(cfg_path) if cfg_path else ""}


# ---------------------------------------------------------------------------
# Tool registry / schemas
# ---------------------------------------------------------------------------

def _str(desc, required=True):
    schema = {"type": "string", "description": desc}
    return schema

def _bool(desc, default=None):
    s = {"type": "boolean", "description": desc}
    if default is not None:
        s["default"] = default
    return s

def _num(desc):
    return {"type": "number", "description": desc}

def _arr(desc, items=None):
    s = {"type": "array", "description": desc}
    if items:
        s["items"] = items
    return s

def _obj(desc, props=None):
    s = {"type": "object", "description": desc}
    if props:
        s["properties"] = props
    return s


TOOLS = [
    {
        "name": "engine_info",
        "description": "Get engine version, detected GEEditor/GERuntime paths, current project root and scene list. Call first.",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
        "handler": tool_engine_info,
    },
    {
        "name": "project_open",
        "description": "Switch the active GEngine project directory (must contain project.geproj).",
        "inputSchema": {
            "type": "object",
            "properties": {"path": _str("Absolute path to the project folder.")},
            "required": ["path"],
            "additionalProperties": False,
        },
        "handler": tool_project_open,
    },
    {
        "name": "project_get",
        "description": "Read project.geproj metadata and list available scenes.",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
        "handler": tool_project_get,
    },
    {
        "name": "scene_list",
        "description": "List all .gescene files in the active project.",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
        "handler": tool_scene_list,
    },
    {
        "name": "scene_read",
        "description": "Read a scene file and return a node tree summary plus the full raw JSON.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": _str("Scene path relative to project root, e.g. assets/scenes/main.gescene")},
            "required": ["path"],
            "additionalProperties": False,
        },
        "handler": tool_scene_read,
    },
    {
        "name": "node_find",
        "description": "Find one node by uid, slash path (e.g. Player/Body) or unique name; returns node JSON and its parent.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid, slash-separated node path, or node name."),
            },
            "required": ["scene", "selector"],
            "additionalProperties": False,
        },
        "handler": tool_node_find,
    },
    {
        "name": "node_create",
        "description": "Create a node under a parent (default scene root), optionally with transform and components. Saves the scene atomically after validation.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "name": _str("New node name."),
                "parent": _str("Parent uid/path/name; omit for scene root."),
                "kind": _str("Node kind, default 'Node'."),
                "uid": _str("Optional explicit uid; generated if omitted (RFC4122 v4)."),
                "active": _bool("Whether the node is active.", True),
                "transform": _obj("Optional transform: position/rotation/scale each 3 numbers.", {
                    "position": _arr("3 numbers", _num("number")),
                    "rotation": _arr("3 numbers (degrees in current engine convention)", _num("number")),
                    "scale": _arr("3 numbers", _num("number")),
                }),
                "components": _arr("Optional component objects, each must have a string 'type'.", _obj("Component")),
            },
            "required": ["scene", "name"],
            "additionalProperties": False,
        },
        "handler": tool_node_create,
    },
    {
        "name": "node_delete",
        "description": "Delete a node (root cannot be deleted). Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name of node to delete."),
            },
            "required": ["scene", "selector"],
            "additionalProperties": False,
        },
        "handler": tool_node_delete,
    },
    {
        "name": "node_rename",
        "description": "Rename a node. Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name."),
                "name": _str("New name."),
            },
            "required": ["scene", "selector", "name"],
            "additionalProperties": False,
        },
        "handler": tool_node_rename,
    },
    {
        "name": "node_set_transform",
        "description": "Merge-set position/rotation/scale on a node. Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name."),
                "position": _arr("Optional 3 numbers.", _num("number")),
                "rotation": _arr("Optional 3 numbers.", _num("number")),
                "scale": _arr("Optional 3 numbers.", _num("number")),
            },
            "required": ["scene", "selector"],
            "additionalProperties": False,
        },
        "handler": tool_node_set_transform,
    },
    {
        "name": "component_add",
        "description": "Add a component (e.g. SpriteComponent, BoxCollider2D) with initial properties. Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name of the node."),
                "type": _str("Component type name."),
                "properties": _obj("Initial component properties, e.g. {\"size\":[10,2],\"color\":[1,0,0,1]}."),
            },
            "required": ["scene", "selector", "type"],
            "additionalProperties": False,
        },
        "handler": tool_component_add,
    },
    {
        "name": "component_set_property",
        "description": "Set one property on a component (dotted path supported, arrays replaced). Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name of the node."),
                "type": _str("Component type name."),
                "index": {"type": "integer", "description": "Index when multiple components share a type.", "default": 0},
                "property": _str("Property name, dotted path e.g. size or color.0."),
                "value": {"description": "New JSON value (number, string, bool, array or object)."},
            },
            "required": ["scene", "selector", "type", "property", "value"],
            "additionalProperties": False,
        },
        "handler": tool_component_set_property,
    },
    {
        "name": "component_remove",
        "description": "Remove a component by type (and optional index). Saves the scene.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "scene": _str("Scene path relative to project root."),
                "selector": _str("uid/path/name of the node."),
                "type": _str("Component type name."),
                "index": {"type": "integer", "description": "Index when multiple components share a type.", "default": 0},
            },
            "required": ["scene", "selector", "type"],
            "additionalProperties": False,
        },
        "handler": tool_component_remove,
    },
    {
        "name": "file_read",
        "description": "Read a text file inside the project root (path escape rejected).",
        "inputSchema": {
            "type": "object",
            "properties": {"path": _str("Relative path.")},
            "required": ["path"],
            "additionalProperties": False,
        },
        "handler": tool_file_read,
    },
    {
        "name": "file_write",
        "description": "Write a UTF-8 (no BOM) text file inside the project root atomically; parent dirs created.",
        "inputSchema": {
            "type": "object",
            "properties": {"path": _str("Relative path."), "content": _str("File content.")},
            "required": ["path", "content"],
            "additionalProperties": False,
        },
        "handler": tool_file_write,
    },
    {
        "name": "asset_list",
        "description": "List asset files under a project subdirectory (default assets), with optional glob pattern.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "path": _str("Directory relative to project root, default assets."),
                "pattern": _str("Glob pattern, default **/*."),
            },
            "additionalProperties": False,
        },
        "handler": tool_asset_list,
    },
    {
        "name": "lua_eval",
        "description": "Execute Lua in the engine headlessly (ge.* bindings) and return print output, GE_LUA_RESULT and errors. Set load_scene=true to load/warm up the project scene first (nodes, prefabs and attached scripts are live); set frames>0 to advance that many deterministic 1/60s scene frames after the script runs. Use for runtime inspection, testing gameplay logic, or calling engine APIs.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "code": _str("Lua source code (either code or file_path)."),
                "file_path": _str("Project-relative Lua file to run (either code or file_path)."),
                "load_scene": {"type": "boolean", "description": "Warm up/load the project start scene before running the script, so ge.get_root(), ge.find_node(), ge.spawn_prefab() and attached node scripts are available.", "default": False},
                "frames": {"type": "integer", "description": "After the script runs, step N deterministic headless frames (1/60s each) with the scene loaded and scripts updating. Implies load_scene. Range 0-36000.", "default": 0},
                "timeout": {"type": "integer", "description": "Timeout seconds, default 300.", "default": 300},
            },
            "additionalProperties": False,
        },
        "handler": tool_lua_eval,
    },
    {
        "name": "run_tests",
        "description": "Run engine unit tests (GE_TEST). Optional filter substring. Returns pass/fail summary and output.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "filter": _str("Optional test name filter."),
                "timeout": {"type": "integer", "default": 600},
            },
            "additionalProperties": False,
        },
        "handler": tool_run_tests,
    },
    {
        "name": "run_smoke",
        "description": "Run the headless smoke test and report whether SMOKE PASS appeared.",
        "inputSchema": {
            "type": "object",
            "properties": {"timeout": {"type": "integer", "default": 300}},
            "additionalProperties": False,
        },
        "handler": tool_run_smoke,
    },
    {
        "name": "export_game",
        "description": "Write a .gebuild config and export a playable build. Supports compress_pak, verify_run and hide_console (PE subsystem patch of the copied exe only). Returns BuildResult JSON.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "name": _str("Game name (defaults to project.geproj name)."),
                "start_scene": _str("Start scene relative path (auto-detected when omitted)."),
                "output_dir": _str("Output directory, default dist/<name>."),
                "executable_name": _str("Exe file name without extension."),
                "compress_pak": _bool("Compress the pak archive.", True),
                "verify_run": _bool("Automatically run the exported exe once to verify.", True),
                "hide_console": _bool("Hide the CMD console window for the shipped exe (development runtime untouched).", False),
                "config_path": _str("Where to save .gebuild, default .mcp/export.gebuild."),
                "timeout": {"type": "integer", "default": 900},
            },
            "additionalProperties": False,
        },
        "handler": tool_export_game,
    },
    {
        "name": "read_logs",
        "description": "Tail the newest engine log file under logs/.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "file": _str("Optional explicit log path relative to project root."),
                "tail": {"type": "integer", "description": "Number of trailing lines, default 200.", "default": 200},
            },
            "additionalProperties": False,
        },
        "handler": tool_read_logs,
    },
    {
        "name": "ai_ask",
        "description": "向 GEngine 内置 AI 助手提问。读取 ai_config.local.json 的 active_provider："
                      "type=mock 或未配置 API Key 时返回离线确定性 Mock 回复（不联网）；"
                      "OpenAI 兼容 provider（base_url + api_key/api_key_env）走 /chat/completions。"
                      "返回 {ok, reply, provider, model, offline, config_path}。",
        "inputSchema": {
            "type": "object",
            "properties": {
                "prompt": _str("必填，要向 AI 助手提出的问题或修改要求。"),
                "system": _str("可选系统提示词（角色/约束）。"),
                "context": _str("可选上下文文本，如代码片段、日志或场景描述。"),
            },
            "required": ["prompt"],
            "additionalProperties": False,
        },
        "handler": tool_ai_ask,
    },
]

TOOL_BY_NAME = {t["name"]: t for t in TOOLS}


def tool_list_payload() -> dict:
    return {
        "tools": [
            {
                "name": t["name"],
                "description": t["description"],
                "inputSchema": t["inputSchema"],
            }
            for t in TOOLS
        ]
    }


def call_tool(name: str, arguments: dict) -> dict:
    arguments = arguments or {}
    started = time.time()
    append_activity("tool_call", tool=name, summary=_args_summary(arguments))
    try:
        tool = TOOL_BY_NAME.get(name)
        if tool is None:
            raise KeyError("unknown tool: %s" % name)
        if not isinstance(arguments, dict):
            raise ValueError("arguments must be an object")
        # Basic required-field validation.
        schema = tool["inputSchema"]
        for req in schema.get("required", []) or []:
            if req not in arguments or arguments[req] is None:
                raise ValueError("missing required argument: %s" % req)
        result = tool["handler"](arguments)
        if not isinstance(result, dict):
            result = {"result": result}
        duration_ms = int((time.time() - started) * 1000)
        append_activity("tool_result", tool=name, ok=True, duration_ms=duration_ms,
                        summary=_result_summary(result))
        _reporter.update_call(name, True, duration_ms)
        if _is_ai_tool(name):
            prompt_text = _prompt_summary(arguments)
            reply_text = _result_summary(result)
            # Bubble summaries are capped at 300 chars; full text stays in ai_prompt/ai_reply.
            append_activity("ai_request", tool=name, summary=prompt_text[:300],
                            ai_prompt=prompt_text[:4000])
            append_activity("ai_response", tool=name, ok=bool(result.get("ok", True)) if isinstance(result, dict) else True,
                            duration_ms=duration_ms, summary=reply_text[:300],
                            ai_reply=reply_text[:4000])
        return result
    except Exception as exc:
        duration_ms = int((time.time() - started) * 1000)
        append_activity("tool_result", tool=name, ok=False, duration_ms=duration_ms,
                        summary=str(exc))
        append_activity("error", tool=name, ok=False, duration_ms=duration_ms, summary=str(exc))
        _reporter.update_call(name, False, duration_ms)
        raise


# ---------------------------------------------------------------------------
# JSON-RPC core (shared by stdio and HTTP transports)
# ---------------------------------------------------------------------------

USAGE = """GEngine MCP server

Usage:
  python ge_mcp.py                    stdio transport (Qoder / Trae / WorkBuddy / Claude Desktop ...)
  python ge_mcp.py --http [port]      Streamable-HTTP transport, default http://127.0.0.1:8765/mcp
                                      (for Doubao Work / 豆包工作 custom connector)
  python ge_mcp.py --status           human-readable live server status
  python ge_mcp.py --status --json    JSON snapshot (servers[] + http health)
  python ge_mcp.py --stop-http        stop HTTP servers recorded in logs/mcp_status/
  python ge_mcp.py --project <dir>    use <dir> as the active project root
  python ge_mcp.py --client <name>    label this stdio client in status files

Status files : <repoRoot>/logs/mcp_status/<pid>.json (heartbeat every 5s)
Activity log : <repoRoot>/logs/mcp_activity.jsonl (rotated at 5MB -> .1)

Env:
  GE_MCP_HTTP_PORT   default HTTP port (8765)
  GE_MCP_HTTP_HOST   default HTTP bind host (127.0.0.1, local machine only)
  GE_MCP_LOG_DIR     override the logs directory for status/activity files
  GE_MCP_CLIENT      default stdio client label
  GE_PROJECT_ROOT / GE_EDITOR_EXE / GE_RUNTIME_EXE / GE_MCP_TIMEOUT  (see module docstring)
"""


def build_response(msg) -> dict | None:
    """Handle one JSON-RPC message and return the response dict.

    Returns None for notifications (no id), which must not be answered.
    """
    if not isinstance(msg, dict):
        return None
    method = msg.get("method")
    msg_id = msg.get("id")
    params = msg.get("params") or {}

    # Notifications have no id and must not be answered.
    if msg_id is None:
        return None

    try:
        if method == "initialize":
            client = params.get("clientInfo", {}) if isinstance(params, dict) else {}
            req_ver = params.get("protocolVersion") if isinstance(params, dict) else None
            version = req_ver if isinstance(req_ver, str) and req_ver else PROTOCOL_VERSION
            client_name = client.get("name") if isinstance(client, dict) else None
            if client_name:
                _tls.client = str(client_name)[:128]
                _reporter.set_client(client_name)
            return {
                "jsonrpc": "2.0",
                "id": msg_id,
                "result": {
                    "protocolVersion": version,
                    "capabilities": {
                        "tools": {"listChanged": False},
                        "resources": {"listChanged": False},
                        "prompts": {"listChanged": False},
                    },
                    "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                    "instructions": "GEngine editor bridge: create nodes/components, edit scenes, run Lua, export games.",
                    "clientInfo": client,
                },
            }
        if method == "ping":
            return {"jsonrpc": "2.0", "id": msg_id, "result": {}}
        if method == "tools/list":
            return {"jsonrpc": "2.0", "id": msg_id, "result": tool_list_payload()}
        if method == "resources/list":
            return {"jsonrpc": "2.0", "id": msg_id, "result": {"resources": []}}
        if method == "resources/templates/list":
            return {"jsonrpc": "2.0", "id": msg_id, "result": {"resourceTemplates": []}}
        if method == "prompts/list":
            return {"jsonrpc": "2.0", "id": msg_id, "result": {"prompts": []}}
        if method == "tools/call":
            name = params.get("name")
            arguments = params.get("arguments") or {}
            try:
                data = call_tool(name, arguments)
                text = json.dumps(data, ensure_ascii=False, indent=2)
                return {
                    "jsonrpc": "2.0",
                    "id": msg_id,
                    "result": {
                        "content": [{"type": "text", "text": text}],
                        "isError": False,
                    },
                }
            except Exception as exc:
                log("tool %s failed: %s" % (name, exc))
                return {
                    "jsonrpc": "2.0",
                    "id": msg_id,
                    "result": {
                        "content": [{
                            "type": "text",
                            "text": json.dumps({"ok": False, "error": str(exc), "tool": name},
                                               ensure_ascii=False, indent=2),
                        }],
                        "isError": True,
                    },
                }
        return {
            "jsonrpc": "2.0",
            "id": msg_id,
            "error": {"code": -32601, "message": "method not found: %s" % method},
        }
    except Exception as exc:
        log("handler error: %s" % exc)
        return {
            "jsonrpc": "2.0",
            "id": msg_id,
            "error": {"code": -32603, "message": "internal error: %s" % exc},
        }


# ---------------------------------------------------------------------------
# stdio transport
# ---------------------------------------------------------------------------

def send_message(msg: dict) -> None:
    sys.stdout.write(json.dumps(msg, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def run_stdio(client: str = "mcp-client") -> int:
    log("starting %s %s (stdio); engine_root=%s root=%s (%s) editor=%s runtime=%s" % (
        SERVER_NAME, SERVER_VERSION, STATE.engine_root, STATE.root,
        STATE.root_source, STATE.editor, STATE.runtime))
    _prune_dead_status_files()
    _tls.client = client
    _reporter.start("stdio", client=client)
    try:
        for raw in sys.stdin:
            line = raw.strip()
            if not line:
                continue
            try:
                msg = json.loads(line)
            except json.JSONDecodeError as exc:
                send_message({"jsonrpc": "2.0", "id": None,
                              "error": {"code": -32700, "message": "parse error: %s" % exc}})
                continue
            resp = build_response(msg)
            if resp is not None:
                send_message(resp)
    except KeyboardInterrupt:
        return 0
    except Exception as exc:
        log("fatal: %s" % exc)
        return 1
    finally:
        _reporter.stop()
    return 0


# ---------------------------------------------------------------------------
# Streamable-HTTP transport (for Doubao Work / 豆包工作 custom connector)
# ---------------------------------------------------------------------------

def _http_log_path() -> Path:
    env = os.environ.get("GE_MCP_HTTP_LOG", "").strip()
    if env:
        return Path(env)
    try:
        base = Path(STATE.engine_root) / "build_agent"
        base.mkdir(parents=True, exist_ok=True)
        return base / "mcp_http.log"
    except Exception:
        return Path(tempfile.gettempdir()) / "ge_mcp_http.log"


def _append_log(path: Path, msg: str) -> None:
    log(msg)
    try:
        with open(path, "a", encoding="utf-8") as f:
            f.write("[%s] %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg))
    except Exception:
        pass


def serve_http(host: str = "127.0.0.1", port: int = 8765) -> int:
    import threading
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

    log_path = _http_log_path()
    lock = threading.Lock()

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        server_version = "GEngine-MCP/1.0"

        def log_message(self, fmt, *args):
            _append_log(log_path, "http %s %s" % (self.address_string(), fmt % args))

        def _send(self, code: int, body: bytes = b"", ctype: str = "application/json; charset=utf-8",
                  extra: dict | None = None) -> None:
            self.send_response(code)
            if body:
                self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
            self.send_header("Access-Control-Allow-Headers", "Content-Type, Accept, Authorization, Mcp-Session-Id, *")
            if extra:
                for k, v in extra.items():
                    self.send_header(k, v)
            self.end_headers()
            if body and self.command != "HEAD":
                try:
                    self.wfile.write(body)
                except Exception:
                    pass

        def do_OPTIONS(self):
            self._send(204)

        def do_HEAD(self):
            self.do_GET()

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path in ("/", "/health", "/info"):
                payload = {
                    "ok": True,
                    "server": SERVER_NAME,
                    "version": SERVER_VERSION,
                    "transport": "streamable-http",
                    "endpoint": "/mcp",
                    "engine_root": str(STATE.engine_root),
                    "editor": str(STATE.editor) if STATE.editor else None,
                    "pid": os.getpid(),
                    "client": _reporter.client,
                    "call_count": _reporter.call_count,
                }
                self._send(200, json.dumps(payload, ensure_ascii=False, indent=2).encode("utf-8"))
                return
            # GET /mcp: this server does not open a server-initiated SSE stream.
            self._send(405, json.dumps({
                "jsonrpc": "2.0", "id": None,
                "error": {"code": -32000, "message": "use POST /mcp (Streamable HTTP)"},
            }).encode("utf-8"), extra={"Allow": "POST, OPTIONS"})

        def do_POST(self):
            try:
                length = int(self.headers.get("Content-Length") or 0)
            except ValueError:
                length = 0
            raw = self.rfile.read(length) if length > 0 else b""
            path, _, query = self.path.partition("?")
            if path not in ("/mcp", "/", "/messages", "/sse"):
                self._send(404, b'{"error":"not found, use /mcp"}')
                return
            # Client identification: X-MCP-Client header wins, then ?client= query.
            client = (self.headers.get("X-MCP-Client") or "").strip()
            if not client and query:
                try:
                    from urllib.parse import parse_qs
                    qs = parse_qs(query)
                    client = (qs.get("client") or [""])[0].strip()
                except Exception:
                    client = ""
            if client:
                _tls.client = client[:128]
                _reporter.set_client(client)
            if not raw.strip():
                # Some clients POST an empty body as a keep-alive probe.
                self._send(202)
                return
            try:
                msg = json.loads(raw.decode("utf-8-sig"))
            except Exception as exc:
                self._send(400, json.dumps({
                    "jsonrpc": "2.0", "id": None,
                    "error": {"code": -32700, "message": "parse error: %s" % exc},
                }).encode("utf-8"))
                return

            with lock:
                if isinstance(msg, list):
                    out = []
                    for item in msg:
                        r = build_response(item)
                        if r is not None:
                            out.append(r)
                    resp = out if out else None
                else:
                    resp = build_response(msg)

            if resp is None:
                self._send(202)
                return

            accept = (self.headers.get("Accept") or "").lower()
            body = json.dumps(resp, ensure_ascii=False)
            if "text/event-stream" in accept and "application/json" not in accept:
                sse = "event: message\ndata: " + body.replace("\n", " ") + "\n\n"
                self._send(200, sse.encode("utf-8"), "text/event-stream; charset=utf-8",
                           extra={"Cache-Control": "no-cache"})
            else:
                self._send(200, body.encode("utf-8"))

    try:
        srv = ThreadingHTTPServer((host, port), Handler)
    except OSError as exc:
        _append_log(log_path, "cannot bind %s:%s: %s" % (host, port, exc))
        print("failed to start: cannot bind %s:%s (%s)" % (host, port, exc), file=sys.stderr)
        return 1
    srv.daemon_threads = True
    url = "http://%s:%d/mcp" % ("127.0.0.1" if host in ("0.0.0.0", "::") else host, port)
    _append_log(log_path, "starting %s %s (http); url=%s engine_root=%s root=%s editor=%s" % (
        SERVER_NAME, SERVER_VERSION, url, STATE.engine_root, STATE.root, STATE.editor))
    print("GEngine MCP HTTP server: %s" % url, flush=True)
    _prune_dead_status_files()
    _reporter.start("http", host=host, port=port, client="mcp-client")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        _reporter.stop()
        try:
            srv.server_close()
        except Exception:
            pass
    return 0


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv=None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)
    http_mode = False
    port = None
    host = os.environ.get("GE_MCP_HTTP_HOST", "127.0.0.1").strip() or "127.0.0.1"
    status_mode = False
    json_mode = False
    stop_http = False
    project = ""
    client = os.environ.get("GE_MCP_CLIENT", "").strip() or "mcp-client"
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--http":
            http_mode = True
            if i + 1 < len(argv) and argv[i + 1].isdigit():
                port = int(argv[i + 1])
                i += 1
        elif a.startswith("--http="):
            http_mode = True
            v = a.split("=", 1)[1]
            if v.isdigit():
                port = int(v)
        elif a == "--host" and i + 1 < len(argv):
            host = argv[i + 1]
            i += 1
        elif a.startswith("--host="):
            host = a.split("=", 1)[1]
        elif a == "--status":
            status_mode = True
        elif a == "--json":
            json_mode = True
        elif a == "--stop-http":
            stop_http = True
        elif a == "--project" and i + 1 < len(argv):
            project = argv[i + 1]
            i += 1
        elif a.startswith("--project="):
            project = a.split("=", 1)[1]
        elif a == "--client" and i + 1 < len(argv):
            client = argv[i + 1]
            i += 1
        elif a.startswith("--client="):
            client = a.split("=", 1)[1]
        elif a in ("-h", "--help"):
            print(USAGE)
            return 0
        i += 1

    if stop_http:
        return cmd_stop_http()
    if status_mode:
        return cmd_status(json_mode)
    if project:
        # Switch the active project root before the transport starts.
        STATE.open_project(project)
    if http_mode:
        if port is None:
            try:
                port = int(os.environ.get("GE_MCP_HTTP_PORT", "8765"))
            except ValueError:
                port = 8765
        return serve_http(host, port)
    return run_stdio(client=client)


if __name__ == "__main__":
    sys.exit(main())
