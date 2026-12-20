"""Build and verify the public notices and the small offline source supplement."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parents[1]
NOTICES = ROOT / "THIRD_PARTY_NOTICES.md"
MKV = Path("core/third_party/symphonia-format-mkv")
MPC = Path("core/third_party/musepack")
LGPL = MPC / "COPYING.LESSER"
HEADER = MPC / "include/mpc/minimax.h"
SOURCE_ZIP = "docs/third-party-sources.zip"
REGISTRY = "registry+https://github.com/rust-lang/crates.io-index"
# These ZIP reader crates include their own notices or attribution format.
# Keep the selected grant verbatim rather than merging it into the MIT list.
UPDATE_LICENSES = {
    ("rawzip", "MIT"): (
        "MIT", "LICENSE.txt", "2af4d13698993a15849a869b4c2ed4954cf251768ad145f371774adb96697e0c"),
    ("miniz_oxide", "MIT OR Zlib OR Apache-2.0"): (
        "MIT", "LICENSE-MIT.md", "ac9859ce4e9a80a4846ee0b453981427f4fc2ba9ac7d0e568de61ab80a53d86d"),
    ("adler2", "0BSD OR MIT OR Apache-2.0"): (
        "0BSD", "LICENSE-0BSD", "a21c914647d33e48cb4d213dfb0749dbb45491514da9d3a8ffc4763cf456217d"),
}

# Keep this list independent of the local filesystem and Git. A release can
# be built from a source archive, and stray work files must never leak into it.
MKV_FILES = (
    "Cargo.toml", "LICENSE", "README.md", "README.crystune.md",
    "src/codecs.rs", "src/demuxer.rs", "src/ebml.rs", "src/lacing.rs",
    "src/lib.rs", "src/schema.rs", "src/segment.rs", "src/tags.rs",
)
SOURCE_FILES = [MKV / name for name in MKV_FILES] + [MPC / "COPYING", HEADER, LGPL]


def metadata():
    # The unfiltered graph covers dependencies specific to any supported
    # platform. Package IDs are opaque, including for local patched crates.
    return json.loads(subprocess.check_output(
        ["cargo", "metadata", "--locked", "--format-version=1"], cwd=ROOT))


def dependencies(graph):
    packages = {p["id"]: p for p in graph["packages"]}
    nodes = {n["id"]: n["deps"] for n in graph["resolve"]["nodes"]}
    core, = (p["id"] for p in packages.values() if p["name"] == "crystune-core")
    pending, visited = [core], set()
    while pending:
        current = pending.pop()
        if current in visited:
            continue
        visited.add(current)
        if current != core:
            yield packages[current]
        for edge in nodes[current]:
            if any(k["kind"] is None for k in edge["dep_kinds"]):
                pending.append(edge["pkg"])


def read(path):
    return path.read_text(encoding="utf-8-sig").strip()


def checked_source(root, relative):
    # Reject links on the path as well as the leaf. Never follow a redirected
    # directory into another checkout, a credential store or an internal folder.
    path = root / relative
    if path.resolve(strict=True) != root.resolve() / relative or not path.is_file():
        raise ValueError(f"Unexpected source path: {relative}")
    return path.read_bytes()


def source_files(root):
    modules = {p.relative_to(root) for p in (root / MKV).rglob("*.rs")}
    expected = {p for p in SOURCE_FILES if p.suffix == ".rs"}
    if modules != expected:
        raise ValueError(f"Review the MKV source list: {sorted(map(str, modules ^ expected))}")
    files = {p.as_posix(): checked_source(root, p) for p in SOURCE_FILES}
    # Only line endings may vary between a Windows checkout and a Unix one.
    license_bytes = files[LGPL.as_posix()].replace(b"\r\n", b"\n")
    if hashlib.sha256(license_bytes).hexdigest() != (
            "dbc8eab1421212bf7b392ea00619f6b8286df50b702d21f6e7382805828a1cef"):
        raise ValueError("Unexpected text for the LGPL 2.1 license")
    return files


def rust_notices():
    # std is linked by rustc and has no entry in the project's Cargo.lock.
    # Use the compiler's own library-only reports, never the whole sysroot.
    rust = Path(subprocess.check_output(
        ["rustc", "--print", "sysroot"], text=True, encoding="utf-8").strip())
    docs = rust / "share/doc/rust"
    if not (docs / "COPYRIGHT-library.html").is_file():
        raise ValueError("Install the official Rust toolchain with COPYRIGHT-library.html")
    contents = checked_source(docs, Path("COPYRIGHT-library.html"))
    if b"Rust Standard Library" not in contents:
        raise ValueError("Unexpected Rust standard library report")
    files = {"rust/COPYRIGHT-library.html": contents}
    for name in ("Unicode-3.0.txt", "BSD-2-Clause.txt", "Apache-2.0.txt", "LLVM-exception.txt"):
        if name[:-4].encode("ascii") in contents:
            files[f"rust/licenses/{name}"] = checked_source(docs, Path("licenses") / name)
    return files


def write_sources(dest, root=ROOT):
    files = {**source_files(root), **rust_notices()}
    # Check the entire set before replacing any previous archive. Fixed timestamps
    # and names omit local file attributes and prevent build paths leaking.
    with tempfile.TemporaryDirectory(dir=dest.parent) as folder:
        temp = Path(folder) / "sources.zip"
        with ZipFile(temp, "w") as out:
            for name, data in sorted(files.items()):
                info = ZipInfo(name)
                info.create_system = 3
                info.external_attr = 0o100644 << 16
                out.writestr(info, data, compress_type=ZIP_DEFLATED)
        with ZipFile(temp) as archive:
            if archive.namelist() != sorted(files) or any(
                    archive.read(name) != data for name, data in files.items()):
                raise ValueError("The packaged source files differ from the inputs")
        temp.replace(dest)


def license_block(text):
    # Preserve all wording, including the exact wording of nonstandard grants.
    return "~~~text\n" + "\n".join(line.rstrip() for line in text.splitlines()) + "\n~~~"


def source_link(package):
    name, version = package["name"], package["version"]
    label = f"{name} {version}"
    if package["source"] == REGISTRY:
        return f"[{label}](https://static.crates.io/crates/{name}/{name}-{version}.crate)"
    if (name == "symphonia-format-mkv" and package["source"] is None
            and Path(package["manifest_path"]).resolve() == ROOT / MKV / "Cargo.toml"):
        return f"**{label}** (patched, included in the source supplement)"
    raise ValueError(f"Review the source and license of {label} before packaging")


def mit_notice(directory):
    path = next((directory / name for name in ("LICENSE-MIT", "LICENSE.txt", "LICENSE")
                 if (directory / name).is_file()), None)
    if path is None:
        raise ValueError(f"Missing MIT license for {directory.name}")
    head, separator, body = read(path).partition("Permission is hereby granted")
    credits = [line for line in head.splitlines() if line.strip()
               and line not in {"MIT License", "The MIT License (MIT)"}]
    if not separator or not credits or "THE SOFTWARE IS PROVIDED" not in body:
        raise ValueError(f"Review the MIT terms for {directory.name}")
    return credits, separator + body, path


def musepack_credits(root):
    # Source files carry several date ranges in addition to the one in COPYING.
    # Include only a reviewed copyright line, never arbitrary local file text.
    credits = set()
    for path in (root / MPC).rglob("*"):
        if path.suffix not in (".c", ".h") or path in (root / HEADER, root / MPC / "common/crc32.c"):
            continue
        data = checked_source(root, path.relative_to(root))
        match = re.match(rb"/\*\s*(Copyright \(c\) \d{4}(?:-\d{4})?, The Musepack Development Team)\s", data)
        if not match:
            raise ValueError(f"Review the native Musepack notices in {path.name}")
        credits.add(match[1].decode("ascii"))
    if not credits:
        raise ValueError("Missing native Musepack credits")
    return sorted(credits)


def render(packages):
    source_files(ROOT)
    icons = ROOT / "scripts/icon-source"
    icon_credits, grant, _ = mit_notice(icons)
    mit = [("Microsoft [Fluent System Icons](https://github.com/microsoft/fluentui-system-icons)"
            " (Music Note 2)", icon_credits),
           ("[Rust standard library](https://github.com/rust-lang/rust/blob/main/COPYRIGHT)",
            ["Copyright (c) The Rust Project Developers (see https://thanks.rust-lang.org)"])]
    mpl = []
    extra = []
    opus = []
    mpl_license = read(ROOT / MKV / "LICENSE")
    for package in sorted(packages, key=lambda p: (p["name"], p["version"])):
        name = package["name"]
        origin = source_link(package)
        directory = Path(package["manifest_path"]).parent
        terms = package["license"]
        if terms == "MPL-2.0" and name.startswith("symphonia"):
            if read(directory / "LICENSE") != mpl_license:
                raise ValueError(f"Review the MPL license in {name}")
            mpl.append(origin)
        elif terms == "BSD-3-Clause" and name == "opusic-sys":
            version = read(directory / "opus/package_version")
            match = re.fullmatch(r'PACKAGE_VERSION="([\d.]+)"', version)
            if not match or read(directory / "LICENSE") != read(directory / "opus/COPYING"):
                raise ValueError("Review the bundled Opus source and notices")
            opus += [f"## Opus {match[1]} and opusic-sys · BSD-3-Clause", origin,
                     license_block(read(directory / "LICENSE"))]
        elif (name, terms) in UPDATE_LICENSES:
            grant_name, filename, digest = UPDATE_LICENSES[name, terms]
            text = read(directory / filename)
            if hashlib.sha256(text.encode("utf-8")).hexdigest() != digest:
                raise ValueError(f"Review the changed {grant_name} text in {name}")
            extra += [f"## {name} · {grant_name}", origin, license_block(text)]
        elif terms in {"MIT", "MIT OR Apache-2.0", "Zlib OR Apache-2.0 OR MIT"} or (
                name == "encoding_rs" and terms == "(Apache-2.0 OR MIT) AND BSD-3-Clause"):
            credits, body, license_file = mit_notice(directory)
            # Sharing the grant is safe only when every word matches. Keep
            # differing terms (e.g. bytemuck) together with their attribution.
            if body.split() == grant.split():
                mit.append((origin, credits))
            else:
                extra += [f"## {name} · MIT", origin, license_block(read(license_file))]
            if name == "encoding_rs":
                extra += ["## encoding_rs · WHATWG data (BSD-3-Clause)",
                          license_block(read(directory / "COPYRIGHT")),
                          license_block(read(directory / "LICENSE-WHATWG"))]
        else:
            raise ValueError(f"Review the license for {name}: {terms}")

    copyright_lines = musepack_credits(ROOT)
    header = read(ROOT / HEADER)
    if "GNU Lesser General Public" not in header or "version 2.1" not in header:
        raise ValueError("Review the license of minimax.h")
    intro = [
        "# Third-party notices",
        "Crystune’s own code uses the [MIT License](LICENSE). These notices cover the "
        "bundled decoder, icon artwork and normal Cargo dependencies across supported targets. "
        "Source links for unmodified crates download the exact versions used.",
        "## Where to find the source",
        "发行包内的 `docs/third-party-sources.zip` 包含修改过的 MKV 模块完整源码、"
        "Musepack 的 `minimax.h` 及相应许可文件。下方链接可下载对应版本的上游源码。",
        f"The source supplement `{SOURCE_ZIP}` is included in each binary package. "
        "In a source checkout the same project files are under `core/third_party/`. "
        "The supplement also contains the compiler’s standard library notices in "
        "`rust/COPYRIGHT-library.html`.",
        "## Symphonia · MPL-2.0",
        "Copyright (c) 2019-2026 The Project Symphonia Developers.",
        "The components below, including our modifications, are available under the "
        "[Mozilla Public License 2.0](https://mozilla.org/MPL/2.0/). "
        f"The complete patched MKV crate, license and change notes are in `{MKV.as_posix()}/` "
        "in the supplement. Other Symphonia sources are available individually below.",
        "\n".join("- " + origin for origin in mpl),
        "## MIT notices",
        "The permission and warranty terms below apply to each entry in this list. "
        "For packages that offer alternative terms we use the MIT option.",
        "The application icon and the note in the Windows UI use artwork adapted from "
        "Music Note 2. The SVGs and license are in `scripts/icon-source/` in the source tree. "
        "Windows button glyphs are drawn using installed system fonts.",
        "\n".join("- " + origin + " — " + " · ".join(credits) for origin, credits in mit),
        license_block(grant),
        *extra, *opus,
        "## Musepack · libmpcdec r475 (BSD-3-Clause)",
        "Crystune includes a modified decoder from [Musepack](https://www.musepack.net/). "
        "The CRC implementation credits the [PNG sample code](https://www.w3.org/TR/PNG-CRCAppendix.html).",
        license_block("\n".join(copyright_lines) + "\n" + read(ROOT / MPC / "COPYING")),
        "### Musepack minimax.h · LGPL-2.1-or-later",
        f"The source supplement includes the unmodified header at `{HEADER.as_posix()}` "
        f"and the full GNU Lesser General Public License version 2.1 at `{LGPL.as_posix()}`. "
        "The decoder uses the short mini and absi macros from that header.",
        license_block(header.split("*/", 1)[0] + "*/"),
    ]
    return "\n\n".join(intro) + "\n"


def check(expected):
    if NOTICES.read_text(encoding="utf-8") != expected:
        raise ValueError("THIRD_PARTY_NOTICES.md is stale. Run scripts/third_party.py --write "
                         "and review the changes.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true", help="regenerate the tracked notices")
    mode.add_argument("--sources", type=Path, help="verify notices and create the source supplement")
    args = parser.parse_args()
    packages = list(dependencies(metadata()))
    expected = render(packages)
    if args.write:
        NOTICES.write_bytes(expected.encode("utf-8"))
    else:
        check(expected)
    if args.sources:
        if args.sources.name != Path(SOURCE_ZIP).name or args.sources.is_symlink():
            raise ValueError("Unexpected source archive destination")
        write_sources(args.sources)
    print(f"Checked {len(packages)} normal Cargo dependencies and native notices.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Third-party notices: {error}")
