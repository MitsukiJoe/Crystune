//! Read the common single, normal-speed MP4 audio edit. Symphonia 0.6.0
//! exposes the unedited media timeline. Do not guess a delay for raw AAC,
//! empty edits, playlists of edits, or tracks with inconsistent clocks.
use std::{
    fs::File,
    io::{BufReader, Read, Seek, SeekFrom},
};
use symphonia::core::{formats::FormatReader, meta::RawValue};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Presentation {
    pub start: u64,
    pub frames: u64,
}

// Older iTunes files can carry exact hexadecimal sample counts instead
// of a useful edit list. Accept only a self-consistent single timeline.
fn smpb(value: &str, media_frames: u64) -> Option<Presentation> {
    let mut fields = value.split_ascii_whitespace();
    let mut next = || u64::from_str_radix(fields.next()?, 16).ok();
    let _reserved = next()?;
    let start = next()?;
    let padding = next()?;
    let frames = next()?;
    if start > 16384
        || padding > 16384
        || frames == 0
        || media_frames > i64::MAX as u64
        || start.checked_add(frames)?.checked_add(padding)? != media_frames
    {
        return None;
    }
    Some(Presentation { start, frames })
}

pub(super) fn for_track(
    path: &str,
    format: &mut dyn FormatReader,
    track_id: u32,
    sample_rate: u32,
    frames: u64,
) -> Option<Presentation> {
    // Use an independent cursor so the demuxer's read-ahead buffer is not
    // disturbed. A second open may fail on removable or network storage.
    let edit = File::open(path)
        .ok()
        .and_then(|file| presentation(file, track_id, sample_rate, frames));
    if edit.is_some_and(|e| e.start > 0 || e.frames < frames) {
        return edit;
    }
    // A global tag is ambiguous when there are several audio tracks.
    if format
        .tracks()
        .iter()
        .filter(|t| t.codec_params.as_ref().and_then(|p| p.audio()).is_some())
        .count()
        != 1
    {
        return edit;
    }
    format
        .metadata()
        .skip_to_latest()
        .and_then(|rev| {
            rev.media.tags.iter().find_map(|tag| match &tag.raw.value {
                RawValue::String(s)
                    if tag
                        .raw
                        .key
                        .eq_ignore_ascii_case("com.apple.iTunes:iTunSMPB") =>
                {
                    smpb(s, frames)
                }
                _ => None,
            })
        })
        .or(edit)
}

#[derive(Clone, Copy)]
struct Atom {
    data: u64,
    end: u64,
}

// Limit work independently of file length. Skip media payloads by offset,
// never allocate according to atom sizes, and never walk outside a parent.
struct Reader<R> {
    io: BufReader<R>,
    position: u64,
    remaining: usize,
}

impl<R: Read + Seek> Reader<R> {
    fn bytes<const N: usize>(&mut self, atom: Atom, offset: u64) -> Option<[u8; N]> {
        let pos = atom.data.checked_add(offset)?;
        if pos.checked_add(N as u64)? > atom.end {
            return None;
        }
        let mut bytes = [0; N];
        // Absolute seeks discard BufReader's read-ahead even for the next
        // field of the same box. Keep adjacent reads in memory.
        let delta = i64::try_from(pos).ok()? - i64::try_from(self.position).ok()?;
        self.io.seek_relative(delta).ok()?;
        self.io.read_exact(&mut bytes).ok()?;
        self.position = pos + N as u64;
        Some(bytes)
    }

    fn find(&mut self, parent: &mut Atom, kind: &[u8; 4]) -> Option<Atom> {
        while parent.data < parent.end {
            self.remaining = self.remaining.checked_sub(1)?;
            let header = self.bytes::<8>(*parent, 0)?;
            let size = u32::from_be_bytes(header[..4].try_into().ok()?);
            let (header_len, end) = match size {
                0 => (8, parent.end),
                1 => (
                    16,
                    parent
                        .data
                        .checked_add(u64::from_be_bytes(self.bytes(*parent, 8)?))?,
                ),
                n => (8, parent.data.checked_add(u64::from(n))?),
            };
            let data = parent.data.checked_add(header_len)?;
            if end < data || end > parent.end {
                return None;
            }
            parent.data = end;
            if &header[4..] == kind {
                return Some(Atom { data, end });
            }
        }
        None
    }

    // Both mvhd.timescale and tkhd.track_ID follow two date fields.
    fn after_dates(&mut self, atom: Atom) -> Option<u32> {
        let offset = match self.bytes::<1>(atom, 0)?[0] {
            0 => 12,
            1 => 20,
            _ => return None,
        };
        Some(u32::from_be_bytes(self.bytes(atom, offset)?))
    }

    fn edit(&mut self, track: u32) -> Option<(u32, u64, u64)> {
        self.position = self.io.seek(SeekFrom::End(0)).ok()?;
        let mut file = Atom {
            data: 0,
            end: self.position,
        };
        let mut movie = self.find(&mut file, b"moov")?;
        let mut fields = movie;
        let mvhd = self.find(&mut fields, b"mvhd")?;
        let scale = self.after_dates(mvhd)?;
        loop {
            let mut trak = self.find(&mut movie, b"trak")?;
            let mut fields = trak;
            let tkhd = self.find(&mut fields, b"tkhd")?;
            if self.after_dates(tkhd)? != track {
                continue;
            }
            let mut edits = self.find(&mut trak, b"edts")?;
            let elst = self.find(&mut edits, b"elst")?;
            let head = self.bytes::<8>(elst, 0)?;
            if head[1..] != [0, 0, 0, 0, 0, 0, 1] {
                return None;
            }
            let (duration, start, rate_offset) = match head[0] {
                0 => (
                    u64::from(u32::from_be_bytes(self.bytes(elst, 8)?)),
                    i64::from(i32::from_be_bytes(self.bytes(elst, 12)?)),
                    16,
                ),
                1 => (
                    u64::from_be_bytes(self.bytes(elst, 8)?),
                    i64::from_be_bytes(self.bytes(elst, 16)?),
                    24,
                ),
                _ => return None,
            };
            if self.bytes::<4>(elst, rate_offset)? != [0, 1, 0, 0] {
                return None;
            }
            return Some((scale, duration, u64::try_from(start).ok()?));
        }
    }
}

fn presentation(
    io: impl Read + Seek,
    track: u32,
    sample_rate: u32,
    media_frames: u64,
) -> Option<Presentation> {
    let (scale, ticks, start) = Reader {
        io: BufReader::new(io),
        position: 0,
        remaining: 512,
    }
    .edit(track)?;
    // elst duration uses the movie clock, but media_time is expressed in
    // track units. The caller only accepts one media tick per PCM frame.
    // Only small priming offsets belong here. A large timeline cut would
    // force an unbounded decode-and-discard on the first read.
    if scale == 0 || sample_rate == 0 || start > 16_384 || media_frames > i64::MAX as u64 {
        return None;
    }
    let remaining = media_frames.checked_sub(start)?;
    let rounded =
        (u128::from(ticks) * u128::from(sample_rate) + u128::from(scale / 2)) / u128::from(scale);
    let frames = u64::try_from(rounded).ok()?;
    // Movie durations may round up to the next tick. The sample table still
    // gives an exact upper bound, including a partially filled final packet.
    let tick = u64::from(sample_rate.div_ceil(scale));
    if frames == 0 || remaining == 0 || frames > remaining.saturating_add(tick) {
        return None;
    }
    // A short last AAC-LC access unit has an exact duration in stts.
    // Use it within one movie tick, but respect an explicit trailing cut
    // when the sample table includes the entire padded packet.
    let frames = if !media_frames.is_multiple_of(1024) && frames.abs_diff(remaining) < tick {
        remaining
    } else {
        frames.min(remaining)
    };
    Some(Presentation { start, frames })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    fn atom(name: &[u8; 4], data: &[u8]) -> Vec<u8> {
        [
            ((data.len() + 8) as u32).to_be_bytes().as_slice(),
            name,
            data,
        ]
        .concat()
    }

    fn movie(delay: i64, ticks: u64, rate: u32) -> Vec<u8> {
        let mut header = vec![0; 12];
        header.extend(1000u32.to_be_bytes());
        let mvhd = atom(b"mvhd", &header);
        let mut edit = vec![1, 0, 0, 0, 0, 0, 0, 1];
        edit.extend(ticks.to_be_bytes());
        edit.extend(delay.to_be_bytes());
        edit.extend(rate.to_be_bytes());
        let mut track = vec![1];
        track.resize(20, 0);
        track.extend(7u32.to_be_bytes());
        let trak = atom(
            b"trak",
            &[atom(b"tkhd", &track), atom(b"edts", &atom(b"elst", &edit))].concat(),
        );
        atom(b"moov", &[mvhd, trak].concat())
    }

    #[test]
    fn fractional_movie_tick_preserves_exact_short_last_packet() {
        // A 1000 Hz movie clock cannot represent 44107 / 44100 s.
        assert_eq!(
            presentation(Cursor::new(movie(1024, 1000, 65536)), 7, 44100, 45131),
            Some(Presentation {
                start: 1024,
                frames: 44107
            })
        );
    }

    #[test]
    fn ignores_unrelated_tracks_unsupported_edits_and_truncated_boxes() {
        let valid = movie(2112, 1000, 65536);
        let read = |bytes: &[u8]| presentation(Cursor::new(bytes), 7, 44100, 47104);
        assert_eq!(
            read(&valid),
            Some(Presentation {
                start: 2112,
                frames: 44100
            })
        );
        assert_eq!(presentation(Cursor::new(&valid), 1, 44100, 47104), None);
        for bad in [
            movie(-1, 1000, 65536),
            movie(1, u64::MAX, 65536),
            movie(0, 1000, 0),
            movie(0, 0, 65536),
        ] {
            assert_eq!(read(&bad), None);
        }
        for n in 0..valid.len() {
            assert_eq!(read(&valid[..n]), None);
        }
        let mut bad = valid;
        bad[..4].copy_from_slice(&1u32.to_be_bytes());
        bad[8..16].copy_from_slice(&u64::MAX.to_be_bytes());
        assert_eq!(read(&bad), None);
    }

    #[test]
    fn smpb_requires_a_consistent_sample_count() {
        let tag = " 00000000 00000840 0000037C 000000000000AC44 00000000";
        assert_eq!(
            smpb(tag, 47104),
            Some(Presentation {
                start: 2112,
                frames: 44100
            })
        );
        assert_eq!(smpb(tag, 45000), None);
        assert_eq!(smpb("0 ffff 0 ffffffffffffffff", 47104), None);
        assert_eq!(smpb("0 0 0 0", 47104), None);
    }

    #[test]
    #[ignore = "requires ffmpeg to generate an unedited M4A"]
    fn ffmpeg_itunes_priming_tag_trims_both_ends() {
        let stamp = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-smpb-{stamp}.m4a"));
        assert!(std::process::Command::new("ffmpeg")
            .args([
                "-v",
                "error",
                "-f",
                "lavfi",
                "-i",
                "anullsrc=r=44100:cl=stereo",
                "-t",
                "1",
                "-c:a",
                "aac",
                "-use_editlist",
                "0"
            ])
            .arg(&path)
            .status()
            .unwrap()
            .success());
        // The generated movie is last, so growing ilst leaves sample offsets
        // unchanged. Insert a real free-form iTunes atom (1024 + 44000 + 100).
        let mut data = std::fs::read(&path).unwrap();
        let value = atom(
            b"----",
            &[
                atom(b"mean", b"\0\0\0\0com.apple.iTunes"),
                atom(b"name", b"\0\0\0\0iTunSMPB"),
                atom(
                    b"data",
                    b"\0\0\0\x01\0\0\0\0 00000000 00000400 00000064 000000000000ABE0",
                ),
            ]
            .concat(),
        );
        let mut end = 0;
        for kind in [b"moov", b"udta", b"meta", b"ilst"] {
            let offset = data.windows(4).rposition(|v| v == kind).unwrap() - 4;
            let size = u32::from_be_bytes(data[offset..offset + 4].try_into().unwrap());
            end = offset + size as usize;
            data[offset..offset + 4].copy_from_slice(&(size + value.len() as u32).to_be_bytes());
        }
        data.splice(end..end, value);
        std::fs::write(&path, data).unwrap();
        let mut handle = crate::open_path(path.to_str().unwrap()).unwrap();
        let mut buf = [0.0; 2048];
        let mut frames = 0;
        loop {
            let n = unsafe { crate::player_core_read_f32(&mut handle, buf.as_mut_ptr(), 1024) };
            assert!((0..=1024).contains(&n));
            if n == 0 {
                break;
            }
            frames += n;
        }
        drop(handle);
        std::fs::remove_file(&path).unwrap();
        assert_eq!(frames, 44000);
    }
}
