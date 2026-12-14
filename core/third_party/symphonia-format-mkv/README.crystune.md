# Vendored `symphonia-format-mkv` 0.6.0

Upstream: https://github.com/pdeljanov/Symphonia (MPL-2.0)

Local changes vs crates.io 0.6.0:

- Treat missing `EditionUID` / `ChapterUID` as non-fatal and synthesize a non-zero UID.
  Many Matroska files omit these fields; failing probe forced Crystune onto Media Foundation
  fallback and dropped embedded chapters / attached-pic covers.
- Soft-ignore a malformed `Chapters` element (and unwind the EBML iterator stack back to `Segment`) so the rest of the demuxer can still open.
- Enforce per-element binary/string caps, cumulative attachment budget, safe timebase tick denominators, and positive rounded sample rates / u16 channel counts against malformed EBML inputs.
