"""Close the visible Windows application during a real scan, then verify its catalogue."""
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time


def close_main_window(pid):
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [callback_type, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    windows = []

    @callback_type
    def visit(hwnd, unused):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            title = ctypes.create_unicode_buffer(512)
            user32.GetWindowTextW(hwnd, title, len(title))
            if "Image Explorer Professional" in title.value:
                windows.append(hwnd)
        return True

    user32.EnumWindows(visit, 0)
    if len(windows) != 1 or not user32.PostMessageW(windows[0], 0x0010, 0, 0):
        raise RuntimeError(f"Unable to send WM_CLOSE to the main window for PID {pid}")


def verify(exe, fixture, root):
    folder = root / "Чертежи"
    folder.mkdir()
    payload = fixture.read_bytes()
    count = 4096
    for i in range(count):
        (folder / f"{i:04}.png").write_bytes(payload)
    data = root / "catalog"
    db = data / "iep.sqlite3"
    proc = subprocess.Popen([exe, "--scan-folder", str(folder)],
                            env=dict(os.environ, IEP_DATA_DIR=str(data)))
    try:
        deadline = time.monotonic() + 45
        while True:
            if proc.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError("The live scan never produced a catalogue batch")
            if db.exists():
                try:
                    with sqlite3.connect(db.as_uri() + "?mode=ro", uri=True) as conn:
                        rows = conn.execute("SELECT COUNT(*) FROM assets").fetchone()[0]
                    conn.close()
                    if rows > 0:
                        break
                except sqlite3.OperationalError:
                    pass
            time.sleep(0.01)
        start = time.monotonic()
        close_main_window(proc.pid)
        if proc.wait(timeout=5) != 0:
            raise RuntimeError("Ordinary WM_CLOSE returned an error")
        elapsed = round((time.monotonic() - start) * 1000)
        with sqlite3.connect(db) as conn:
            final = conn.execute("SELECT COUNT(*) FROM assets").fetchone()[0]
            integrity = conn.execute("PRAGMA integrity_check").fetchall()
        conn.close()
        files = list(folder.iterdir())
        if not (0 < rows <= final < count and integrity == [("ok",)]):
            raise RuntimeError(f"Scan cancellation failed: {rows=} {final=} {integrity=}")
        if len(files) != count or any(path.read_bytes() != payload for path in files):
            raise RuntimeError("Scan changed source images")
        return dict(pid=proc.pid, elapsedMs=elapsed, committedAtRequest=rows,
                    committedAtExit=final, originalFilesChecked=count, sqliteIntegrity="ok",
                    exeSha256=hashlib.sha256(Path(exe).read_bytes()).hexdigest())
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        report = verify(str(Path(sys.argv[1]).resolve()), Path(sys.argv[2]), Path(directory))
    output = json.dumps(report, indent=2)
    Path(sys.argv[3]).write_text(output, encoding="utf-8")
    print(output)
