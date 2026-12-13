"""Actual EXE worker protocol smoke: no user catalogue, no overwrite, corrupt input."""
import pathlib
import struct
import subprocess
import sys
import tempfile

def main():
    exe = pathlib.Path(sys.argv[1]).resolve()
    fixture = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        output = root / "preview.rgba"
        def run(source, target, mode="--wic-preview-worker"):
            return subprocess.run([str(exe), mode, str(source), str(target)],
                                  timeout=25, check=False).returncode
        assert run(fixture, output) == 0
        data = output.read_bytes()
        magic, width, height = struct.unpack_from("<III", data)
        assert magic == 0x31504549 and 0 < width <= 2048 and 0 < height <= 2048
        assert len(data) == 12 + width * height * 4
        assert run(fixture, output) != 0 and output.read_bytes() == data
        corrupt = root / "bad.png"
        corrupt.write_bytes(b"not an image")
        invalid = root / "invalid.rgba"
        assert run(corrupt, invalid) != 0 and not invalid.exists()
        qt = root / "qt.rgba"
        assert run(fixture, qt, "--qt-preview-worker") == 0
        magic, width, height = struct.unpack_from("<III", qt.read_bytes())
        assert magic == 0x31504549 and 0 < width <= 2048 and 0 < height <= 2048
        assert qt.stat().st_size == 12 + width * height * 4
        print("WIC and Qt separate process protocols: PASS")
if __name__ == "__main__":
    main()
