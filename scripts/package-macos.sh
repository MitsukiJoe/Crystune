#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd -P)"
cd "$root"
case "$(uname -m)" in
  arm64) arch=arm64 ;;
  x86_64) arch=x64 ;;
  *) echo "Unsupported macOS architecture" >&2; exit 2 ;;
esac
if [[ "$(uname -s)" != Darwin ]]; then
  echo "Packaging requires macOS" >&2
  exit 2
fi
case "${1:-}" in
  '') bash scripts/build-macos.sh ;;
  --skip-build) ;;
  *) echo "Usage: bash scripts/package-macos.sh [--skip-build]" >&2; exit 2 ;;
esac

name="Crystune-0.2.0-macos-$arch"
bundle="Crystune.app/Contents"
binary="$bundle/MacOS/Crystune"
source_dir="$root/build/macos/Release"
[[ -x "$source_dir/$binary" ]] || { echo "Missing executable in Crystune.app" >&2; exit 1; }
[[ ! -L dist ]] || { echo "Refusing a symlinked dist directory" >&2; exit 1; }
mkdir -p dist
stage="$(mktemp -d "$root/dist/.crystune-macos.XXXXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
package="$stage/$name"
mkdir -p "$package/$bundle/MacOS" "$package/$bundle/Resources" "$package/docs"

# Whitelist the unsigned Xcode bundle and public documents. Never copy the
# Release directory, debug symbols, build settings, or an entire docs tree.
export COPYFILE_DISABLE=1
for entry in "$binary" "$bundle/Info.plist" "$bundle/Resources/Crystune.icns" "$bundle/PkgInfo"; do
  if [[ "$entry" == "$bundle/PkgInfo" && ! -e "$source_dir/$entry" ]]; then continue; fi
  [[ -f "$source_dir/$entry" && ! -L "$source_dir/$entry" ]] || exit 1
  cp -p "$source_dir/$entry" "$package/$entry"
done
for entry in README.md README.en.md LICENSE THIRD_PARTY_NOTICES.md \
             docs/packaging.md docs/codec-matrix.md docs/release-notes.md \
             docs/windows-queue-zh.webp docs/windows-queue-en.webp \
             docs/windows-player-zh.webp docs/windows-player-en.webp docs/windows-mini.webp \
             docs/crystune-icon.svg docs/crystune-themes.svg \
             docs/download-zh.svg docs/download-en.svg; do
  [[ -f "$entry" && ! -L "$entry" ]] || exit 1
  cp "$entry" "$package/$entry"
done
python3 -B scripts/third_party.py --sources "$package/docs/third-party-sources.zip"

(
  cd "$stage"
  zip -q -X -r "$name.zip" "$name"
  unzip -q "$name.zip" -d verify
  [[ -x "verify/$name/$binary" ]] || { echo "ZIP lost executable permission" >&2; exit 1; }
  diff -qr "$name" "verify/$name"
  shasum -a 256 "$name.zip" > "$name.zip.sha256"
  shasum -a 256 -c "$name.zip.sha256"
)

# Publish only after a complete extraction and byte-for-byte comparison.
for entry in "$name" "$name.zip" "$name.zip.sha256"; do
  [[ ! -L "dist/$entry" ]] || { echo "Refusing symlinked output" >&2; exit 1; }
done
[[ ! -d "dist/$name.zip" && ! -d "dist/$name.zip.sha256" ]] || exit 1
if [[ -e "dist/$name" ]]; then mv "dist/$name" "$stage/previous"; fi
mv "$package" "dist/$name"
mv "$stage/$name.zip" "$stage/$name.zip.sha256" dist/
printf '%s\n' "dist/$name/" "dist/$name.zip" "dist/$name.zip.sha256"
