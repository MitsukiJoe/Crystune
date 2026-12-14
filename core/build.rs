fn main() {
    let musepack_sources = [
        "src/musepack_bridge.c",
        "third_party/musepack/libmpcdec/huffman.c",
        "third_party/musepack/libmpcdec/mpc_decoder.c",
        "third_party/musepack/libmpcdec/mpc_reader.c",
        "third_party/musepack/libmpcdec/streaminfo.c",
        "third_party/musepack/libmpcdec/mpc_bits_reader.c",
        "third_party/musepack/libmpcdec/mpc_demux.c",
        "third_party/musepack/libmpcdec/requant.c",
        "third_party/musepack/libmpcdec/synth_filter.c",
        "third_party/musepack/common/crc32.c",
    ];
    // Cargo watches directories recursively. Both public and private headers
    // affect the layout shared by the bridge and the bundled C decoder.
    println!("cargo:rerun-if-changed=third_party/musepack");
    println!("cargo:rerun-if-changed=src/musepack_bridge.c");
    println!("cargo:rerun-if-changed=src/musepack_bridge.h");

    cc::Build::new()
        .include("third_party/musepack/include")
        .include("third_party/musepack/libmpcdec")
        .include("third_party/musepack/common")
        // Tables store bit positions. A 32-bit table wraps at only 512 MiB.
        .define("LONG_SEEK_TABLE", None)
        .define("FAST_MATH", None)
        .define("CVD_FASTLOG", None)
        .files(musepack_sources)
        .warnings(false)
        .compile("crystune_musepack");
}
