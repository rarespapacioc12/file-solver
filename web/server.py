"""FileSolver web console: a local server that runs filesolver.exe and streams its output.

    python web/server.py            # http://127.0.0.1:8765, opens the browser
    python web/server.py --port 9000 --no-browser

Only the standard library. Binds to 127.0.0.1 only. Every command is built from a
whitelist (never through a shell), and every API call must carry the X-FileSolver
header, which a cross-site page cannot send without a CORS preflight we never grant.

Environment overrides: FILESOLVER_EXE (the console exe), FILESOLVER_DATA (data folder).
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import re
import subprocess
import sys
import threading
import time
import uuid
import webbrowser
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

WEB_DIR = Path(__file__).resolve().parent
REPO = WEB_DIR.parent
STATIC = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/index.html": ("index.html", "text/html; charset=utf-8"),
    "/style.css": ("style.css", "text/css; charset=utf-8"),
    "/app.js": ("app.js", "text/javascript; charset=utf-8"),
}
FONT = re.compile(r"/fonts/([a-z0-9-]+\.woff2)")
CSP = ("default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; img-src 'self' data:; "
       "connect-src 'self'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'")


# ---------------------------------------------------------------- environment

def find_exe() -> Path | None:
    env = os.environ.get("FILESOLVER_EXE")
    candidates = [Path(env)] if env else []
    candidates += [
        REPO / "build" / "filesolver.exe",
        Path(os.environ.get("LOCALAPPDATA", "")) / "FileSolver" / "filesolver.exe",
    ]
    return next((p for p in candidates if p.is_file()), None)


def data_dir() -> Path:
    env = os.environ.get("FILESOLVER_DATA")
    return Path(env) if env else Path(os.environ.get("LOCALAPPDATA", "")) / "FileSolver"


def known_downloads() -> Path:
    try:
        class GUID(ctypes.Structure):
            _fields_ = [("a", wintypes.DWORD), ("b", wintypes.WORD), ("c", wintypes.WORD), ("d", ctypes.c_ubyte * 8)]

        g = GUID(0x374DE290, 0x123F, 0x4565, (ctypes.c_ubyte * 8)(0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B))
        p = ctypes.c_wchar_p()
        if ctypes.windll.shell32.SHGetKnownFolderPath(ctypes.byref(g), 0, None, ctypes.byref(p)) == 0:
            r = Path(p.value)
            ctypes.windll.ole32.CoTaskMemFree(p)
            return r
    except (AttributeError, OSError):
        pass
    return Path.home() / "Downloads"


def read_config(exe: Path | None) -> dict:
    """Globals and subject codes of the subjects.cfg the exe reads (the one next to it)."""
    out = {"path": None, "globals": {}, "subjects": [], "decoys": [], "categories": []}
    if not exe:
        return out
    cfg = exe.parent / "subjects.cfg"
    if not cfg.is_file():
        return out
    out["path"] = str(cfg)
    section = None
    for raw in cfg.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        m = re.fullmatch(r"\[(.+)\]", line)
        if m:
            name = m.group(1).strip()
            if name.lower().startswith("category "):
                out["categories"].append(name[9:].strip())
                section = None
            else:
                section = name
                out["subjects"].append(name)
            continue
        if "=" in line:
            k, v = (s.strip() for s in line.split("=", 1))
            if section is None and not out["subjects"]:
                out["globals"][k] = v
            elif section and k == "dest" and v.lower() == "keep":
                out["decoys"].append(section)
    out["subjects"] = [s for s in out["subjects"] if s not in out["decoys"]]
    return out


def watcher_running() -> bool:
    try:
        h = ctypes.windll.kernel32.OpenMutexW(0x00100000, False, "Local\\FileSolver.Watcher")
    except (AttributeError, OSError):
        return False
    if h:
        ctypes.windll.kernel32.CloseHandle(h)
        return True
    return False


# ---------------------------------------------------------------- commands

ID = re.compile(r"[0-9a-fA-F]{8}")


def _text(v, name: str, required: bool) -> str | None:
    if v is None or (isinstance(v, str) and v.strip() == ""):
        if required:
            raise ValueError(f"{name} is required")
        return None
    if not isinstance(v, str) or len(v) > 2000 or any(c in v for c in "\0\r\n"):
        raise ValueError(f"{name} is not valid text")
    v = v.strip()
    if v.startswith("-"):
        raise ValueError(f"{name} cannot start with '-'")
    return v


def _id(v, name: str = "ID", allow_last: bool = False) -> str:
    v = (v or "").strip()
    if allow_last and v.lower() == "last":
        return "last"
    if not ID.fullmatch(v):
        raise ValueError(f"{name} must be 8 hex digits" + (" or 'last'" if allow_last else ""))
    return v.lower()


def build_args(cmd: str, a: dict) -> list[str]:
    a = a or {}
    opt = lambda flag, key: [flag, v] if (v := _text(a.get(key), key, False)) else []  # noqa: E731
    if cmd in ("dryrun", "once"):
        return ["--dry-run" if cmd == "dryrun" else "--once"] + (["--rescan"] if a.get("rescan") else [])
    if cmd == "watch":
        return []
    if cmd == "explain":
        return ["--explain", _text(a.get("file"), "file", True)]
    if cmd == "evaluate":
        return ["--evaluate", _text(a.get("dir"), "dir", True)]
    if cmd in ("scan", "review", "journal", "corrections", "install", "uninstall"):
        return ["--" + cmd]
    if cmd == "accept":
        return ["--accept", _id(a.get("id"))] + opt("--to", "to") + opt("--reason", "reason")
    if cmd == "reject":
        return ["--reject", _id(a.get("id"))] + opt("--reason", "reason")
    if cmd == "undo":
        return ["--undo", _id(a.get("id"), allow_last=True)]
    if cmd == "correct":
        return ["--correct", _text(a.get("file"), "file", True), "--to", _text(a.get("to"), "to", True)] + opt(
            "--reason", "reason")
    if cmd == "forget":
        return ["--forget", _id(a.get("id"))]
    raise ValueError(f"unknown command {cmd!r}")


def _make_kill_on_close_job():
    """Windows job object: every filesolver.exe we start dies when this server dies for any
    reason (Ctrl+C, closed terminal, killed by the OS). Without it a `watch` started from the
    browser could outlive the server and keep the single-instance watcher mutex."""
    if os.name != "nt":
        return None
    try:
        k = ctypes.windll.kernel32

        class Basic(ctypes.Structure):
            _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64),
                        ("LimitFlags", wintypes.DWORD), ("MinimumWorkingSetSize", ctypes.c_size_t),
                        ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                        ("Affinity", ctypes.c_size_t), ("PriorityClass", wintypes.DWORD),
                        ("SchedulingClass", wintypes.DWORD)]

        class IoCounters(ctypes.Structure):
            _fields_ = [(n, ctypes.c_uint64) for n in ("r", "w", "o", "rb", "wb", "ob")]

        class Extended(ctypes.Structure):
            _fields_ = [("Basic", Basic), ("Io", IoCounters), ("ProcessMemoryLimit", ctypes.c_size_t),
                        ("JobMemoryLimit", ctypes.c_size_t), ("PeakProcessMemoryUsed", ctypes.c_size_t),
                        ("PeakJobMemoryUsed", ctypes.c_size_t)]

        k.CreateJobObjectW.restype = wintypes.HANDLE
        k.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        k.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
        k.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        job = k.CreateJobObjectW(None, None)
        if not job:
            return None
        info = Extended()
        info.Basic.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if not k.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)):
            return None
        return job
    except (AttributeError, OSError):
        return None


JOB = _make_kill_on_close_job()


class Run:
    """One filesolver process; its output is kept so a reloaded page can re-attach."""

    def __init__(self, exe: Path, cmd: str, args: list[str]):
        self.id = uuid.uuid4().hex[:12]
        self.cmd, self.args = cmd, args
        self.started = time.time()
        self.events: list[dict] = []
        self.done = False
        self.cond = threading.Condition()
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        self.proc = subprocess.Popen([str(exe), *args], cwd=str(exe.parent), stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=flags)
        if JOB:
            ctypes.windll.kernel32.AssignProcessToJobObject(JOB, wintypes.HANDLE(int(self.proc._handle)))
        threading.Thread(target=self._pump, daemon=True).start()

    def _push(self, ev: dict) -> None:
        with self.cond:
            self.events.append(ev)
            self.cond.notify_all()

    def _pump(self) -> None:
        assert self.proc.stdout
        for raw in iter(self.proc.stdout.readline, b""):
            self._push({"t": "out", "d": raw.decode("utf-8", "replace").rstrip("\r\n")})
        code = self.proc.wait()
        with self.cond:
            self.events.append({"t": "exit", "code": code, "ms": int((time.time() - self.started) * 1000)})
            self.done = True
            self.cond.notify_all()

    def stop(self) -> None:
        if self.proc.poll() is None:
            self.proc.kill()

    def summary(self) -> dict:
        return {"id": self.id, "cmd": self.cmd, "args": self.args, "started": self.started, "done": self.done}


class State:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.current: Run | None = None
        self.runs: dict[str, Run] = {}

    def start(self, exe: Path, cmd: str, args: list[str]) -> Run:
        with self.lock:
            if self.current and not self.current.done:
                raise RuntimeError("another command is still running")
            r = Run(exe, cmd, args)
            self.current = r
            self.runs[r.id] = r
            for old in list(self.runs)[:-20]:  # keep the last 20
                del self.runs[old]
            return r


STATE = State()


# ---------------------------------------------------------------- HTTP

class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "FileSolverWeb/1"

    def log_message(self, fmt, *args):  # quiet
        pass

    # -- helpers
    def _host_ok(self) -> bool:
        host = (self.headers.get("Host") or "").lower()
        port = self.server.server_address[1]
        return host in (f"127.0.0.1:{port}", f"localhost:{port}")

    def _api_ok(self) -> bool:
        if not self._host_ok() or self.headers.get("X-FileSolver") != "1":
            self._json(403, {"error": "forbidden"})
            return False
        return True

    def _json(self, code: int, obj) -> None:
        body = json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _body(self) -> dict:
        n = int(self.headers.get("Content-Length") or 0)
        if n > 65536:
            raise ValueError("request too large")
        if n and "application/json" not in (self.headers.get("Content-Type") or ""):
            raise ValueError("expected JSON")
        return json.loads(self.rfile.read(n) or b"{}")

    def _stream_start(self) -> None:
        self.send_response(200)
        self.send_header("Content-Type", "application/x-ndjson; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Transfer-Encoding", "chunked")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()

    def _chunk(self, events: list[dict]) -> None:
        data = "".join(json.dumps(e, ensure_ascii=False) + "\n" for e in events).encode()
        self.wfile.write(f"{len(data):x}\r\n".encode() + data + b"\r\n")
        self.wfile.flush()

    def _stream_end(self) -> None:
        self.wfile.write(b"0\r\n\r\n")
        self.wfile.flush()

    # -- routes
    def do_GET(self):
        url = urlparse(self.path)
        font = FONT.fullmatch(url.path)
        if url.path in STATIC or font:
            if not self._host_ok():
                return self._json(403, {"error": "forbidden"})
            if font:
                file, ctype, cache = WEB_DIR / "fonts" / font.group(1), "font/woff2", "public, max-age=604800"
            else:
                name, ctype = STATIC[url.path]
                file, cache = WEB_DIR / name, "no-cache"
            try:
                body = file.read_bytes()
            except OSError:
                return self._json(404, {"error": "not found"})
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", cache)
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            if ctype.startswith("text/html"):
                self.send_header("Content-Security-Policy", CSP)
                self.send_header("X-Frame-Options", "DENY")
            self.end_headers()
            self.wfile.write(body)
            return
        if not url.path.startswith("/api/") or not self._api_ok():
            if not url.path.startswith("/api/"):
                self._json(404, {"error": "not found"})
            return
        q = parse_qs(url.query)
        try:
            if url.path == "/api/info":
                return self._json(200, self.info())
            if url.path == "/api/files":
                return self._json(200, self.files())
            if url.path == "/api/stream":
                return self.stream(q.get("id", [""])[0], int(q.get("from", ["0"])[0]))
            if url.path == "/api/log":
                return self.log_tail(int(q.get("lines", ["150"])[0]))
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            return
        self._json(404, {"error": "not found"})

    def do_POST(self):
        url = urlparse(self.path)
        if not self._api_ok():
            return
        try:
            body = self._body()
        except (ValueError, json.JSONDecodeError) as e:
            return self._json(400, {"error": str(e)})
        if url.path == "/api/run":
            exe = find_exe()
            if not exe:
                return self._json(500, {"error": "filesolver.exe not found (build it, or set FILESOLVER_EXE)"})
            try:
                args = build_args(str(body.get("cmd", "")), body.get("args") or {})
                r = STATE.start(exe, body["cmd"], args)
            except ValueError as e:
                return self._json(400, {"error": str(e)})
            except RuntimeError as e:
                return self._json(409, {"error": str(e)})
            return self._json(200, r.summary())
        if url.path == "/api/stop":
            r = STATE.current
            if r and not r.done:
                r.stop()
                return self._json(200, {"stopped": r.id})
            return self._json(200, {"stopped": None})
        self._json(404, {"error": "not found"})

    # -- API bodies
    def info(self) -> dict:
        exe = find_exe()
        cfg = read_config(exe)
        g = cfg["globals"]
        cur = STATE.current
        return {
            "exe": str(exe) if exe else None,
            "config": cfg["path"],
            "root": g.get("root"),
            "downloads": g.get("downloads") or str(known_downloads()),
            "data": str(data_dir()),
            "semantic": g.get("semantic", "off"),
            "non_academic": g.get("non_academic", "keep"),
            "subjects": cfg["subjects"],
            "decoys": cfg["decoys"],
            "categories": cfg["categories"],
            "watcher": watcher_running(),
            "current": cur.summary() if cur and not cur.done else None,
        }

    def files(self) -> dict:
        exe = find_exe()
        d = Path(read_config(exe)["globals"].get("downloads") or known_downloads())
        items = []
        try:
            with os.scandir(d) as it:
                for e in it:
                    try:
                        if e.is_file(follow_symlinks=False):
                            st = e.stat()
                            items.append({"name": e.name, "path": e.path, "size": st.st_size, "mtime": st.st_mtime})
                    except OSError:
                        continue
        except OSError as e:
            return {"dir": str(d), "files": [], "error": str(e)}
        items.sort(key=lambda x: -x["mtime"])
        return {"dir": str(d), "files": items[:400]}

    def stream(self, rid: str, start: int) -> None:
        r = STATE.runs.get(rid)
        if not r:
            return self._json(404, {"error": "no such run"})
        self._stream_start()
        i = max(0, start)
        while True:
            with r.cond:
                if i >= len(r.events) and not r.done:
                    r.cond.wait(15)
                batch = r.events[i:]
                finished = r.done
            if batch:
                i += len(batch)
                self._chunk(batch)
            elif not finished:
                self._chunk([{"t": "ping"}])  # heartbeat: a closed tab shows up as a broken pipe
            if finished and i >= len(r.events):
                break
        self._stream_end()

    def log_tail(self, lines: int) -> None:
        path = data_dir() / "filesolver.log"
        self._stream_start()
        pos = 0
        try:
            with open(path, "rb") as f:
                f.seek(0, 2)
                size = f.tell()
                f.seek(max(0, size - 200_000))
                tail = f.read().decode("utf-8", "replace").splitlines()[-max(1, min(lines, 2000)):]
                pos = size
            self._chunk([{"t": "out", "d": s} for s in tail] + [{"t": "mark", "d": "following " + str(path)}])
        except OSError:
            self._chunk([{"t": "mark", "d": "no log yet at " + str(path) + "; waiting"}])
        last_ping = time.time()
        buf = b""
        while True:
            time.sleep(0.5)
            try:
                size = path.stat().st_size
                if size < pos:  # rotated
                    pos = 0
                if size > pos:
                    with open(path, "rb") as f:
                        f.seek(pos)
                        buf += f.read()
                        pos = f.tell()
                    *done, buf = buf.split(b"\n")
                    if done:
                        self._chunk([{"t": "out", "d": d.decode("utf-8", "replace").rstrip("\r")} for d in done])
                        last_ping = time.time()
            except OSError:
                pass
            if time.time() - last_ping > 10:
                self._chunk([{"t": "ping", "watcher": watcher_running()}])
                last_ping = time.time()


def main() -> None:
    ap = argparse.ArgumentParser(description="FileSolver web console")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    a = ap.parse_args()
    srv = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    srv.daemon_threads = True
    url = f"http://127.0.0.1:{a.port}/"
    exe = find_exe()
    print(f"FileSolver web console on {url}")
    print(f"  exe: {exe or 'NOT FOUND (build first or set FILESOLVER_EXE)'}")
    print("  Ctrl+C to quit")
    if not a.no_browser:
        threading.Timer(0.4, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if STATE.current:
            STATE.current.stop()
        srv.server_close()


if __name__ == "__main__":
    sys.exit(main())
