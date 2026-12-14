import pathlib
import struct
import subprocess
import tempfile
import wave
import zlib


ROOT = pathlib.Path(__file__).resolve().parent


def ffmpeg(*args):
    subprocess.run(
        ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *map(str, args)],
        check=True,
    )


def read_vint(data, offset, identifier=False):
    first = data[offset]
    width = 1
    while width <= 8 and not first & (0x80 >> (width - 1)):
        width += 1
    if width > 8:
        raise ValueError("invalid EBML integer")
    value = int.from_bytes(data[offset : offset + width], "big")
    if not identifier:
        value &= (1 << (7 * width)) - 1
    return value, width


def remove_chapter_uids(data, start=0, end=None):
    end = len(data) if end is None else end
    masters = {0x18538067, 0x1043A770, 0x45B9, 0xB6}
    removed = 0
    while start < end:
        element, id_len = read_vint(data, start, True)
        size, size_len = read_vint(data, start + id_len)
        body = start + id_len + size_len
        after = min(body + size, end)
        if element in {0x45BC, 0x73C4}:
            total = after - start
            if total < 2 or total > 128:
                raise ValueError("unexpected chapter UID size")
            data[start:after] = bytes([0xEC, 0x80 | (total - 2)]) + bytes(total - 2)
            removed += 1
        elif element in masters:
            removed += remove_chapter_uids(data, body, after)
        start = after
    return removed


def png_chunk(kind, payload):
    return (
        struct.pack(">I", len(payload))
        + kind
        + payload
        + struct.pack(">I", zlib.crc32(kind + payload))
    )


with tempfile.TemporaryDirectory(prefix="crystune-fixtures-") as temporary:
    temporary = pathlib.Path(temporary)
    source = temporary / "source.wav"
    with wave.open(str(source), "wb") as wav:
        wav.setparams((2, 2, 44100, 0, "NONE", "not compressed"))
        wav.writeframes(
            b"".join(
                struct.pack("<hh", ((frame % 64) - 32) * 64, -((frame % 64) - 32) * 64)
                for frame in range(44100)
            )
        )
    metadata = temporary / "chapters.txt"
    metadata.write_text(
        ";FFMETADATA1\n"
        "title=Synthetic chapter regression\n"
        "[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=500\ntitle=First\n"
        "[CHAPTER]\nTIMEBASE=1/1000\nSTART=500\nEND=1000\ntitle=Second\n",
        encoding="utf-8",
    )
    ffmpeg("-i", source, "-c:a", "wavpack", ROOT / "wavpack_stereo.wv")
    ffmpeg(
        "-i", source, "-i", metadata, "-map_metadata", "1", "-map_chapters", "1",
        "-c:a", "libmp3lame", "-b:a", "32k", "-id3v2_version", "3",
        ROOT / "id3_chapters.mp3",
    )
    cover = temporary / "cover.png"
    cover.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 2, 0, 0, 0))
        + png_chunk(b"IDAT", zlib.compress((b"\x00" + b"\x40\x80\xc0" * 16) * 16))
        + png_chunk(b"IEND", b"")
    )
    matroska = ROOT / "mkv_chapters_without_uids.mka"
    ffmpeg(
        "-i", source, "-i", metadata, "-map_metadata", "1", "-map_chapters", "1",
        "-c:a", "flac", "-attach", cover, "-metadata:s:t", "mimetype=image/png",
        "-metadata:s:t", "filename=cover.png",
        "-write_crc32", "0", matroska,
    )
    data = bytearray(matroska.read_bytes())
    if remove_chapter_uids(data) < 2:
        raise RuntimeError("chapter UID regression fixture was not modified")
    matroska.write_bytes(data)
    private_paths = (temporary, pathlib.Path.home())
    for name in ("wavpack_stereo.wv", "id3_chapters.mp3", matroska.name):
        data = (ROOT / name).read_bytes()
        if any(
            spelling.encode(encoding) in data
            for path in private_paths
            for spelling in (str(path), path.as_posix())
            for encoding in ("utf-8", "utf-16-le", "utf-16-be")
        ):
            raise RuntimeError(f"{name} contains a private generation path")
