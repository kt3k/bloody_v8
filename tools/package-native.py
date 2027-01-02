#!/usr/bin/env python3
"""Packs lib/ and the license files into the archive that `Ffi.archives` in package.blood names.

Usage: tools/package-native.py TARGET OUTPUT.tar.gz

Run tools/fetch-v8.sh first. TARGET is Blood's name for the system, such as linux-x64.
"""
import gzip
import io
import json
import pathlib
import subprocess
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
LIBRARIES = ["librusty_v8.a", "libbloody_v8_temporal.a"]
WINDOWS_LIBRARIES = ["rusty_v8.lib", "bloody_v8_temporal.lib"]


def crate_licenses():
    """The license files of the crates in the Temporal library."""
    metadata = json.loads(subprocess.check_output(
        ["cargo", "metadata", "--locked", "--format-version", "1",
         "--manifest-path", str(ROOT / "native/temporal/Cargo.toml")]))
    for package in metadata["packages"]:
        if package["source"] is None:
            continue
        name = f"{package['name']}-{package['version']}"
        files = [p for p in pathlib.Path(package["manifest_path"]).parent.iterdir()
                 if p.is_file() and p.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE"))]
        if not files:
            yield f"licenses/crates/{name}/LICENSE", f"{package['license']}\n".encode()
        for path in files:
            yield f"licenses/crates/{name}/{path.name}", path.read_bytes()


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    target, output = sys.argv[1:]
    entries = {f"lib/{name}": (ROOT / "lib" / name).read_bytes() 
               for name in (WINDOWS_LIBRARIES if target.startswith("windows-") else LIBRARIES)}
    for path in (ROOT / "native/licenses").iterdir():
        entries[f"licenses/{path.name}"] = path.read_bytes()
    entries["licenses/bloody_v8"] = (ROOT / "LICENSE").read_bytes()
    entries.update(crate_licenses())
    # Fixed times, owners and order, so that the same input gives the same archive.
    with open(output, "wb") as raw, gzip.GzipFile("", "wb", 6, raw, mtime=0) as packed, \
            tarfile.open(fileobj=packed, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name in sorted(entries):
            info = tarfile.TarInfo(name)
            info.size = len(entries[name])
            info.mode = 0o644
            tar.addfile(info, io.BytesIO(entries[name]))
    print(f"{target}: {output}, {pathlib.Path(output).stat().st_size} bytes")


if __name__ == "__main__":
    main()
