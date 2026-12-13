"""Exercise the deployed GUI in two independent Windows processes."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def verify(exe, root):
    processes = {}
    results = {}
    try:
        for mode in ("normal", "emergency"):
            data = root / mode
            data.mkdir()
            environment = dict(os.environ, IEP_DATA_DIR=str(data),
                               IEP_SMOKE_MARKER=str(data / "ready"),
                               IEP_CLOSE_TRIGGER=str(data / "close"), IEP_CLOSE_MODE=mode)
            processes[mode] = subprocess.Popen([exe, "--shutdown-probe"], env=environment)
        for mode, process in processes.items():
            deadline = time.monotonic() + 20
            while not (root / mode / "ready").exists():
                if process.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(f"{mode}: PID {process.pid} failed to start")
                time.sleep(0.02)
        for mode, expected, seconds in (("emergency", 86, 2), ("normal", 0, 5)):
            process = processes[mode]
            start = time.monotonic()
            (root / mode / "close").touch()
            code = process.wait(timeout=seconds)
            elapsed = round((time.monotonic() - start) * 1000)
            if code != expected:
                raise RuntimeError(f"{mode}: exit code {code}, expected {expected}")
            if mode == "emergency" and processes["normal"].poll() is not None:
                raise RuntimeError("Emergency exit also closed the independent instance")
            saved = any(b"window_geometry" in path.read_bytes()
                        for path in (root / mode).rglob("*.ini"))
            if saved != (mode == "normal"):
                raise RuntimeError(f"{mode}: unexpected exit settings state {saved}")
            results[mode] = dict(pid=process.pid, exitCode=code, elapsedMs=elapsed,
                                 windowGeometrySaved=saved)
        return results
    finally:
        for process in processes.values():
            if process.poll() is None:
                process.kill()
            process.wait()


if __name__ == "__main__":
    executable = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as directory:
        report = verify(str(executable), Path(directory))
    report["exeSha256"] = hashlib.sha256(executable.read_bytes()).hexdigest()
    output = json.dumps(report, indent=2)
    Path(sys.argv[2]).write_text(output, encoding="utf-8")
    print(output)
