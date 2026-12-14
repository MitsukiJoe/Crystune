"""Check local Markdown links and screenshots inside a release ZIP, without extracting it."""

from pathlib import Path
import posixpath
import re
import sys
from urllib.parse import unquote, urlsplit
from zipfile import ZipFile


def check(archive):
    with ZipFile(archive) as package:
        # Windows PowerShell can use backslashes in ZIP member names. Markdown
        # always uses forward slashes. Match case even on Windows for GitHub.
        prefix = archive.stem + "/"
        entries = {}
        for entry in package.infolist():
            name = entry.filename.replace("\\", "/")
            if name.startswith(prefix) and not entry.is_dir():
                entries[name[len(prefix):]] = entry

        readmes = ("README.md", "README.en.md")
        images = set()
        for name in (*readmes, "docs/release-notes.md", "docs/codec-matrix.md", "docs/packaging.md"):
            if name not in entries or not entries[name].file_size:
                sys.exit(f"Missing or empty document: {name}")
            text = package.read(entries[name]).decode("utf-8")
            has_image = False
            # The bundled guides use inline Markdown links. Fragments stay in
            # the current document and external URLs need no local file.
            for image, href in re.findall(r"(!?)\[[^\]]*\]\(([^)]*)\)", text):
                url = urlsplit(href)
                if url.scheme or url.netloc or not url.path:
                    if image:
                        sys.exit(f"{name} needs a local image path: {href}")
                    continue
                target = posixpath.normpath(posixpath.join(posixpath.dirname(name), unquote(url.path)))
                if target not in entries or not entries[target].file_size:
                    sys.exit(f"{name} links to a missing or empty file: {href}")
                if image:
                    images.add(target)
                    has_image = True
            if name in readmes and not has_image:
                sys.exit(f"No screenshots in {name}")

        screenshots = {name for name in entries if name.endswith(".webp")}
        if images != screenshots:
            sys.exit(f"Check packaged README screenshots: {sorted(images ^ screenshots)}")
        print(f"Checked local document links and {len(images)} screenshots in {archive.name}.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: check-package-docs.py <release.zip>")
    check(Path(sys.argv[1]))
