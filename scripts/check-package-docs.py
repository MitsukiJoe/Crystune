"""Check local Markdown and HTML links and images inside a release ZIP, without extracting it."""

from html.parser import HTMLParser
from pathlib import Path
import posixpath
import re
import sys
from urllib.parse import unquote, urlsplit
from zipfile import ZipFile


IMAGE_SUFFIXES = (".webp", ".svg")


class _HtmlLinkParser(HTMLParser):
    """Collect local image sources and anchor targets embedded in Markdown HTML."""

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.refs = []

    def handle_starttag(self, tag, attrs):
        attr_map = dict(attrs)
        if tag.lower() == "img" and "src" in attr_map:
            self.refs.append(("!", attr_map["src"]))
        elif tag.lower() == "a" and "href" in attr_map:
            self.refs.append(("", attr_map["href"]))


def _extract_refs(text):
    """Strip fenced code blocks and yield (is_image_marker, href) pairs."""
    stripped = re.sub(r"(?ms)^```[^\n]*\n.*?^```\s*$", "", text)
    refs = list(re.findall(r"(!?)\[[^\]]*\]\(([^)]*)\)", stripped))
    parser = _HtmlLinkParser()
    parser.feed(stripped)
    parser.close()
    refs.extend(parser.refs)
    return refs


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
            # The bundled guides use inline Markdown links and HTML tags. Fragments
            # stay in the current document and external URLs need no local file.
            for image, raw_href in _extract_refs(text):
                href = raw_href.strip()
                if href.startswith("<") and ">" in href:
                    href = href[1:href.index(">")].strip()
                elif href:
                    href = href.split()[0]
                url = urlsplit(href)
                if url.scheme or url.netloc or not url.path:
                    if image:
                        sys.exit(f"{name} needs a local image path: {raw_href}")
                    continue
                target = posixpath.normpath(posixpath.join(posixpath.dirname(name), unquote(url.path)))
                if target not in entries or not entries[target].file_size:
                    sys.exit(f"{name} links to a missing or empty file: {raw_href}")
                if image:
                    images.add(target)
                    has_image = True
            if name in readmes and not has_image:
                sys.exit(f"No screenshots or images in {name}")

        packaged_images = {name for name in entries if name.endswith(IMAGE_SUFFIXES)}
        if images != packaged_images:
            sys.exit(f"Check packaged README images: {sorted(images ^ packaged_images)}")
        print(f"Checked local document links and {len(images)} images in {archive.name}.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: check-package-docs.py <release.zip>")
    check(Path(sys.argv[1]))
