"""Render a concise GitHub Release body for a tagged Crystune build."""

import argparse
from pathlib import Path
import re
import sys


TAG_RE = re.compile(r"^v[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$")
REPO_RE = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")
PREV_TAG_RE = re.compile(r"^[0-9A-Za-z._/-]+$")


def build_body(tag: str, version: str, repo: str, sha256_line: str, previous_tag: str = "") -> str:
    """Build the markdown body for a GitHub Release."""
    asset_zip = f"Crystune-{version}-windows-x64.zip"
    asset_sha = f"{asset_zip}.sha256"
    asset_sig = f"{asset_zip}.sig"
    base_dl = f"https://github.com/{repo}/releases/download/{tag}"
    base_blob = f"https://github.com/{repo}/blob/{tag}"

    lines = [
        "Windows x64 便携版。更新包已签名，EXE 未做 Authenticode 代码签名。  ",
        "Portable Windows x64 build with a signed update archive. The EXE has no Authenticode signature.",
        "",
        "| 平台 / Platform | 下载 / Download | 说明 / Notes |",
        "| --- | --- | --- |",
        (
            f"| Windows x64 | [{asset_zip}]({base_dl}/{asset_zip}) | "
            f"Windows 10 / 11 (64-bit) · [SHA-256]({base_dl}/{asset_sha}) · "
            f"[更新签名 / Signature]({base_dl}/{asset_sig}) |"
        ),
        "",
        "Press `Ctrl+,` → **常规与窗口 → 界面语言 → English** to switch language.",
        "",
        f"- 使用说明、快捷键与支持格式见 [README]({base_blob}/README.md) / [English README]({base_blob}/README.en.md)",
        f"- 校验方法与本地数据说明见 [release-notes.md]({base_blob}/docs/release-notes.md)",
        "- macOS 版仍需真机验证，暂未附带预编译包",
        "",
        "```text",
        sha256_line,
        "```",
    ]
    if previous_tag and previous_tag != tag:
        lines.extend(["", f"**Full Changelog**: https://github.com/{repo}/compare/{previous_tag}...{tag}"])
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True, help="Release Git tag (e.g. v0.2.0)")
    parser.add_argument("--version", required=True, help="Package version without leading v (e.g. 0.2.0)")
    parser.add_argument("--repo", required=True, help="GitHub repository owner/name")
    parser.add_argument("--sha256-file", required=True, help="Path to the generated .zip.sha256 file")
    parser.add_argument("--previous-tag", default="", help="Optional previous Git tag for compare link")
    parser.add_argument("--output", default="", help="Optional output markdown file path")
    args = parser.parse_args(argv)

    if not TAG_RE.fullmatch(args.tag):
        sys.exit(f"Invalid --tag: {args.tag}")
    if args.version != args.tag[1:]:
        sys.exit(f"--version ({args.version}) must match --tag ({args.tag}) without leading 'v'")
    if not REPO_RE.fullmatch(args.repo):
        sys.exit(f"Invalid --repo: {args.repo}")

    previous_tag = args.previous_tag.strip()
    if previous_tag and not PREV_TAG_RE.fullmatch(previous_tag):
        sys.exit(f"Invalid --previous-tag: {previous_tag}")

    sha_path = Path(args.sha256_file)
    if not sha_path.is_file():
        sys.exit(f"Missing --sha256-file: {sha_path}")
    sha_line = sha_path.read_text(encoding="utf-8-sig").strip()
    expected_suffix = f"  Crystune-{args.version}-windows-x64.zip"
    if not sha_line.endswith(expected_suffix):
        sys.exit(f"Unexpected .sha256 content (expected suffix {expected_suffix!r}): {sha_line!r}")
    digest = sha_line[: -len(expected_suffix)]
    if not HEX64_RE.fullmatch(digest):
        sys.exit(f"Invalid SHA-256 digest in {sha_path}: {digest!r}")

    body = build_body(args.tag, args.version, args.repo, sha_line, previous_tag)
    if args.output:
        Path(args.output).write_text(body, encoding="utf-8", newline="\n")
    else:
        sys.stdout.write(body)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
