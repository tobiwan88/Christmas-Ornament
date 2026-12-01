#!/usr/bin/env python3
"""Host bridge & HTTP/SSE server for the TREE-01 Three.js 3D Ornament Visualizer.

Spawns the Zephyr native_sim executable (directly inside the container or via
`container exec -i` / `docker exec -i`), streams live @SIM JSON telemetry to
the browser over Server-Sent Events (/events), serves the Three.js frontend and
real KiCad GLB models (render/build/tree-{a,b}.glb), and forwards control
commands from the UI to native_sim's shell.

Usage:
  python3 firmware/sim/run_sim.py                 # open http://127.0.0.1:8765
  python3 firmware/sim/run_sim.py --headless-smoke
"""

from __future__ import annotations

import argparse
import http.server
import json
import os
import queue
import re
import shutil
import socketserver
import subprocess
import sys
import threading
import time
import urllib.parse
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
VIS_DIR = Path(__file__).resolve().parent / "visualizer"
RENDER_BUILD_DIR = REPO_ROOT / "render" / "build"
HW_GEN_DIR = REPO_ROOT / "hardware" / "gen"
NATIVE_SIM_BIN_IN_CONTAINER = "/workspace/build/native_sim/zephyr/zephyr.exe"

ALLOWED_CMD_RE = re.compile(r"^[a-zA-Z0-9 _.:-]+$")


def load_hardware_geometry() -> dict:
    """Import exact LED positions, outline polygon, and mounting holes from hardware/gen."""
    sys.path.insert(0, str(HW_GEN_DIR))
    import tree_geometry as tg  # noqa: E402
    import tree_outline as to  # noqa: E402

    leds = []
    for board_name in ("B", "A"):
        for item in tg.led_placements(board_name):
            leds.append({
                "ref": item["ref"],
                "pair": item["pair"],
                "board": board_name,
                "x_mm": item["x"],
                "y_mm": item["y"],
            })

    return {
        "board_w_mm": to.W,
        "board_h_mm": to.H,
        "board_thick_mm": 1.0,
        "gap_mm": 12.0,
        "leds": leds,
        "mount_holes_mm": [[x, y] for _nm, x, y, _d, _pl in tg.holes() if _nm.startswith("H_MOUNT")],
        "hang_hole_mm": [to.HANG_HOLE[0], to.HANG_HOLE[1]],
        "outline_mm": [[x, y] for x, y in tg.outline_polygon()],
        "ant_keepout_mm": [[x, y] for x, y in tg.antenna_keepout_polygon()],
    }


class SimRunner:
    """Manages native_sim subprocess and broadcasts @SIM telemetry frames."""

    def __init__(self, container_name: str):
        self.container_name = container_name
        self.proc: subprocess.Popen[str] | None = None
        self.latest_frame: dict | None = None
        self.subscribers: set[queue.Queue[str]] = set()
        self.lock = threading.Lock()
        self._stop = threading.Event()
        self._reader_thread: threading.Thread | None = None

    def _build_cmd(self) -> list[str]:
        if Path(NATIVE_SIM_BIN_IN_CONTAINER).exists():
            return [NATIVE_SIM_BIN_IN_CONTAINER]
        if shutil.which("container"):
            return [
                "container",
                "exec",
                "-i",
                self.container_name,
                "bash",
                "-lc",
                f"exec {NATIVE_SIM_BIN_IN_CONTAINER}",
            ]
        if shutil.which("docker"):
            return [
                "docker",
                "exec",
                "-i",
                self.container_name,
                "bash",
                "-lc",
                f"exec {NATIVE_SIM_BIN_IN_CONTAINER}",
            ]
        raise RuntimeError("No native_sim binary or container/docker runtime found")

    def start(self) -> None:
        cmd = self._build_cmd()
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self._reader_thread = threading.Thread(target=self._read_loop, daemon=True)
        self._reader_thread.start()

    def stop(self) -> None:
        self._stop.set()
        if self.proc is not None:
            try:
                if self.proc.stdin:
                    self.proc.stdin.close()
                self.proc.terminate()
                self.proc.wait(timeout=2)
            except Exception:
                try:
                    self.proc.kill()
                except Exception:
                    pass

    def send_command(self, line: str) -> bool:
        clean = line.strip()
        if not clean or len(clean) > 120 or not ALLOWED_CMD_RE.match(clean):
            return False
        if not (clean.startswith("sim ") or clean.startswith("tree ")):
            return False
        with self.lock:
            if self.proc is None or self.proc.stdin is None or self.proc.poll() is not None:
                return False
            self.proc.stdin.write(clean + "\n")
            self.proc.stdin.flush()
            return True

    def subscribe(self) -> queue.Queue[str]:
        q: queue.Queue[str] = queue.Queue(maxsize=32)
        with self.lock:
            if len(self.subscribers) >= 16:
                raise RuntimeError("Too many SSE clients")
            self.subscribers.add(q)
            if self.latest_frame is not None:
                q.put_nowait(json.dumps(self.latest_frame))
        return q

    def unsubscribe(self, q: queue.Queue[str]) -> None:
        with self.lock:
            self.subscribers.discard(q)

    def _read_loop(self) -> None:
        assert self.proc is not None and self.proc.stdout is not None
        for raw in self.proc.stdout:
            if self._stop.is_set():
                break
            line = raw.strip()
            if not line.startswith("@SIM "):
                continue
            payload = line[5:]
            try:
                parsed = json.loads(payload)
            except json.JSONDecodeError:
                continue
            with self.lock:
                self.latest_frame = parsed
                dead = []
                for q in self.subscribers:
                    try:
                        q.put_nowait(payload)
                    except queue.Full:
                        try:
                            q.get_nowait()
                            q.put_nowait(payload)
                        except Exception:
                            dead.append(q)
                for q in dead:
                    self.subscribers.discard(q)


class ThreadingHTTPServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def make_handler(runner: SimRunner, geometry_json: bytes):
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, format: str, *args) -> None:  # noqa: A002
            return

        def _send_bytes(self, code: int, ctype: str, data: bytes) -> None:
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self) -> None:  # noqa: N802
            path = urllib.parse.urlparse(self.path).path

            if path == "/events":
                try:
                    q = runner.subscribe()
                except RuntimeError:
                    self._send_bytes(503, "text/plain", b"Too many SSE subscribers")
                    return
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-cache")
                self.send_header("Connection", "keep-alive")
                self.end_headers()
                try:
                    while True:
                        try:
                            msg = q.get(timeout=5.0)
                            self.wfile.write(f"data: {msg}\n\n".encode("utf-8"))
                            self.wfile.flush()
                        except queue.Empty:
                            self.wfile.write(b": keepalive\n\n")
                            self.wfile.flush()
                except (BrokenPipeError, ConnectionResetError):
                    pass
                finally:
                    runner.unsubscribe(q)
                return

            if path == "/api/geometry":
                self._send_bytes(200, "application/json", geometry_json)
                return

            if path in ("/assets/tree-a.glb", "/assets/tree-b.glb"):
                glb_path = RENDER_BUILD_DIR / Path(path).name
                if glb_path.is_file():
                    self._send_bytes(200, "model/gltf-binary", glb_path.read_bytes())
                else:
                    self._send_bytes(404, "text/plain", b"GLB not found")
                return

            if path == "/" or path == "/index.html":
                target = VIS_DIR / "index.html"
                ctype = "text/html; charset=utf-8"
            elif path == "/style.css":
                target = VIS_DIR / "style.css"
                ctype = "text/css; charset=utf-8"
            elif path == "/app.js":
                target = VIS_DIR / "app.js"
                ctype = "application/javascript; charset=utf-8"
            else:
                self._send_bytes(404, "text/plain", b"Not found")
                return

            if not target.is_file():
                self._send_bytes(404, "text/plain", b"Not found")
                return
            self._send_bytes(200, ctype, target.read_bytes())

        def do_POST(self) -> None:  # noqa: N802
            path = urllib.parse.urlparse(self.path).path
            if path != "/cmd":
                self._send_bytes(404, "text/plain", b"Not found")
                return
            origin = self.headers.get("Origin")
            if origin is not None:
                parsed_origin = urllib.parse.urlparse(origin)
                if parsed_origin.hostname not in ("127.0.0.1", "localhost"):
                    self._send_bytes(403, "application/json", b'{"ok":false}')
                    return
            ctype = (self.headers.get("Content-Type") or "").split(";", 1)[0].strip().lower()
            if ctype != "application/json":
                self._send_bytes(415, "application/json", b'{"ok":false}')
                return
            length = int(self.headers.get("Content-Length", "0"))
            if length <= 0 or length > 1024:
                self._send_bytes(400, "application/json", b'{"ok":false}')
                return
            raw = self.rfile.read(length)
            try:
                body = json.loads(raw.decode("utf-8"))
            except Exception:
                self._send_bytes(400, "application/json", b'{"ok":false}')
                return
            cmd = str(body.get("cmd", ""))
            ok = runner.send_command(cmd)
            self._send_bytes(200 if ok else 400, "application/json",
                             b'{"ok":true}' if ok else b'{"ok":false}')

    return Handler


def wait_for_predicate(q: queue.Queue[str], pred, timeout_s: float = 5.0) -> dict | None:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        rem = max(0.05, deadline - time.monotonic())
        try:
            raw = q.get(timeout=rem)
            data = json.loads(raw)
            if pred(data):
                return data
        except queue.Empty:
            continue
    return None


def run_headless_smoke(runner: SimRunner) -> int:
    q = runner.subscribe()
    try:
        f0 = wait_for_predicate(q, lambda d: d.get("mode") == "ACTIVE" and len(d.get("leds", [])) == 16, 6.0)
        if f0 is None:
            print("FAIL: did not receive initial ACTIVE @SIM frame", file=sys.stderr)
            return 1
        print(f"OK initial frame: mode={f0['mode']} vbat={f0['vbat']}mV rail={f0['rail']}uA d10={f0['d10']}")

        assert runner.send_command("sim effect 2")
        f_eff = wait_for_predicate(q, lambda d: d.get("eff") == 2, 3.0)
        if f_eff is None:
            print("FAIL: effect switch to 2 not reflected", file=sys.stderr)
            return 1
        print(f"OK effect switch: eff={f_eff['eff']} rail={f_eff['rail']}uA")

        assert runner.send_command("sim vbat 1950")
        f_low = wait_for_predicate(q, lambda d: d.get("mode") == "LOW_BAT_OFF" and d.get("tps") == 0, 3.0)
        if f_low is None:
            print("FAIL: 1950 mV did not trigger LOW_BAT_OFF", file=sys.stderr)
            return 1
        print(f"OK cut-off: mode={f_low['mode']} tps={f_low['tps']} leds[0]={f_low['leds'][0]}")

        assert runner.send_command("sim vbat 2350")
        f_rec = wait_for_predicate(q, lambda d: d.get("mode") == "ACTIVE" and d.get("tps") == 1, 3.0)
        if f_rec is None:
            print("FAIL: 2350 mV did not re-arm ACTIVE", file=sys.stderr)
            return 1
        print(f"OK re-arm: mode={f_rec['mode']} tps={f_rec['tps']} vbat={f_rec['vbat']}mV")
        return 0
    finally:
        runner.unsubscribe(q)


def main() -> int:
    parser = argparse.ArgumentParser(description="TREE-01 3D Ornament Visualizer & Sim Bridge")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--container", default=os.environ.get("FW_CONTAINER", "tree_build"))
    parser.add_argument("--headless-smoke", action="store_true",
                        help="Verify native_sim telemetry and command round-trip, then exit.")
    args = parser.parse_args()

    geometry_json = json.dumps(load_hardware_geometry()).encode("utf-8")
    runner = SimRunner(args.container)
    runner.start()

    try:
        if args.headless_smoke:
            return run_headless_smoke(runner)

        server = ThreadingHTTPServer((args.host, args.port), make_handler(runner, geometry_json))
        print(f"TREE-01 3D Visualizer running at http://{args.host}:{args.port}")
        print("Press Ctrl+C to stop.")
        server.serve_forever()
    except KeyboardInterrupt:
        return 0
    finally:
        runner.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
