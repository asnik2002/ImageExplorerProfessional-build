"""Packaged EXE smoke for parent-managed WIC and Qt, including fail-closed paths."""
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

def main():
    exe = pathlib.Path(sys.argv[1]).resolve()
    fixture = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="iep worker ") as tmp:
        root = pathlib.Path(tmp)
        env = dict(os.environ, IEP_DATA_DIR=str(root / "must-not-exist"))
        corrupt = root / "bad.png"
        corrupt.write_bytes(b"not an image")

        def run(source, target, mode, *extra):
            result = subprocess.run([str(exe), mode, str(source), str(target), *extra],
                                    timeout=35, check=False, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            print(f"{mode}: {source.name} => exit {result.returncode} "
                  f"stderr={result.stderr.decode(errors='replace')[-2000:]}", flush=True)
            return result.returncode

        failures = []
        for name in ("wic", "qt"):
            mode = f"--{name}-preview-worker"
            output = root / f"{name}.rgba"
            rc = run(fixture, output, mode)
            if rc != 0:
                failures.append(f"{mode} expected success, got {rc}")
                continue
            data = output.read_bytes()
            magic, width, height = struct.unpack_from("<III", data)
            assert magic == 0x31504549 and 0 < width <= 2048 and 0 < height <= 2048
            assert len(data) == 12 + width * height * 4
            assert run(fixture, output, mode) != 0 and output.read_bytes() == data
            invalid = root / f"invalid-{name}.rgba"
            assert run(corrupt, invalid, mode) != 0 and not invalid.exists()
            direct = root / f"unmanaged-{name}.rgba"
            assert run(fixture, direct, f"--managed-{name}-preview-worker",
                       "2048", "2048", "0") != 0 and not direct.exists()
        assert not (root / "must-not-exist").exists(), "Worker created catalogue directory"
        assert not failures, "; ".join(failures)
        print("WIC and Qt parent-managed process protocols: PASS")
if __name__ == "__main__":
    main()
