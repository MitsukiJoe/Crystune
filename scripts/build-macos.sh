#!/usr/bin/env bash
set -euo pipefail

project_root="$(cd "$(dirname "$0")/.." && pwd)"
machine_arch="$(uname -m)"
case "$machine_arch" in
  arm64) rust_target="aarch64-apple-darwin" ;;
  x86_64) rust_target="x86_64-apple-darwin" ;;
  *) echo "Unsupported macOS architecture: $machine_arch" >&2; exit 2 ;;
esac

cd "$project_root"
export CARGO_TARGET_DIR="$project_root/target"
cargo_home="${CARGO_HOME:-$HOME/.cargo}"
export CARGO_ENCODED_RUSTFLAGS="--remap-path-prefix=$project_root=crystune"$'\x1f'"--remap-path-prefix=$cargo_home=cargo"
cargo build --locked --workspace --release --target "$rust_target"
core_library="$CARGO_TARGET_DIR/$rust_target/release/libcrystune_core.a"
cmake -S platform/macos -B build/macos -G Xcode \
  -DCMAKE_OSX_ARCHITECTURES="$machine_arch" \
  -DCRYSTUNE_CORE_LIB="$core_library"
cmake --build build/macos --config Release
ctest --test-dir build/macos -C Release --output-on-failure
echo "$project_root/build/macos/Release/Crystune.app"
