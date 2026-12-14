"""Prove that Cargo rebuilds the native archive for header-only changes."""

import json
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]


def native_archive():
    output = subprocess.check_output(
        ["cargo", "check", "--locked", "-p", "crystune-core", "--message-format=json"],
        cwd=ROOT,
        text=True,
        encoding="utf-8",
    )
    for line in output.splitlines():
        event = json.loads(line)
        if event["reason"] == "build-script-executed" and "crystune-core" in event["package_id"]:
            archive = Path(event["out_dir"]) / "libcrystune_musepack.a"
            return archive.stat().st_mtime_ns
    raise RuntimeError("Missing Musepack build output")


def main():
    previous = native_archive()
    if native_archive() != previous:
        raise RuntimeError("An unchanged build unexpectedly regenerated the archive")
    for relative in ("include/mpc/mpc_types.h", "libmpcdec/internal.h", "libmpcdec/mpc_bits_reader.h"):
        header = ROOT / "core/third_party/musepack" / relative
        before = header.stat()
        try:
            # Cargo's rerun-if-changed uses modification times. No source bytes
            # are edited and the header's original time is restored even on failure.
            os.utime(header)
            current = native_archive()
            if current <= previous:
                raise RuntimeError(f"Native archive was reused after touching {relative}")
            previous = current
        finally:
            os.utime(header, ns=(before.st_atime_ns, before.st_mtime_ns))
        print(f"Rebuilt native decoder after touching {relative}")


if __name__ == "__main__":
    main()
