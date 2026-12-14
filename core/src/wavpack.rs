use std::{
    fs::File,
    io::{BufReader, Read, Seek, SeekFrom},
};

use wavicle::{block::HEADER_LEN, format::MAX_BLOCK_SIZE, BlockHeader};

use crate::{player_info, player_metadata};

pub(super) struct WavPackState {
    pub info: player_info,
    pub metadata: player_metadata,
    pub position_frames: u64,
    reader: BufReader<File>,
    file_len: u64,
    first_offset: u64,
    next_offset: u64,
    total_frames: u64,
    expected_frame: u64,
    version: u16,
    bits_per_sample: u32,
    is_float: bool,
    block: Vec<u8>,
    pending: Vec<f32>,
    pending_start: u64,
    pending_offset: usize,
}

fn header_at(
    reader: &mut BufReader<File>,
    file_len: u64,
    offset: u64,
) -> Result<Option<BlockHeader>, String> {
    if offset >= file_len {
        return Ok(None);
    }
    reader
        .seek(SeekFrom::Start(offset))
        .map_err(|e| format!("wavpack seek: {e}"))?;
    let mut bytes = [0u8; HEADER_LEN];
    let available = (file_len - offset).min(HEADER_LEN as u64) as usize;
    reader
        .read_exact(&mut bytes[..available])
        .map_err(|e| format!("wavpack header read: {e}"))?;
    if available < 4 || &bytes[..4] != b"wvpk" {
        return Ok(None);
    }
    if available < HEADER_LEN {
        return Err("truncated wavpack header".into());
    }
    let size = u32::from_le_bytes(bytes[4..8].try_into().unwrap());
    if !(HEADER_LEN as u32 - 8..=MAX_BLOCK_SIZE - 8).contains(&size) {
        return Err("invalid wavpack block size".into());
    }
    let header = BlockHeader::parse(&bytes).map_err(|e| format!("wavpack header: {e}"))?;
    if header.block_len() as u64 > file_len - offset {
        return Err("truncated wavpack block".into());
    }
    if header.block_samples > 0 && !(header.flags.initial_block() && header.flags.final_block()) {
        return Err("multichannel wavpack blocks are unsupported".into());
    }
    Ok(Some(header))
}

fn first_offset(reader: &mut BufReader<File>, file_len: u64) -> Result<u64, String> {
    if file_len < HEADER_LEN as u64 {
        return Err("truncated wavpack file".into());
    }
    let mut prefix = [0u8; 10];
    reader
        .read_exact(&mut prefix)
        .map_err(|e| format!("wavpack prefix: {e}"))?;
    if &prefix[..3] != b"ID3" {
        return Ok(0);
    }
    if !matches!(prefix[3], 2..=4) || prefix[6..10].iter().any(|b| b & 0x80 != 0) {
        return Err("invalid wavpack ID3 prefix".into());
    }
    let size = prefix[6..10]
        .iter()
        .fold(0u64, |value, byte| (value << 7) | u64::from(*byte));
    let footer = if prefix[3] == 4 && prefix[5] & 0x10 != 0 {
        10
    } else {
        0
    };
    Ok(10 + size + footer)
}

fn total_frames_from_headers(
    reader: &mut BufReader<File>,
    file_len: u64,
    first: u64,
) -> Result<u64, String> {
    let mut offset = first;
    let mut frames = 0;
    while let Some(header) = header_at(reader, file_len, offset)? {
        if header.block_samples > 0 {
            if header.block_index != frames {
                return Err("non-contiguous wavpack blocks".into());
            }
            frames += u64::from(header.block_samples);
        }
        offset += header.block_len() as u64;
    }
    Ok(frames)
}

impl WavPackState {
    pub fn open(path: &str) -> Result<Self, String> {
        let file = File::open(path).map_err(|e| format!("open wavpack: {e}"))?;
        let file_len = file
            .metadata()
            .map_err(|e| format!("wavpack file size: {e}"))?
            .len();
        let mut reader = BufReader::new(file);
        let mut offset = first_offset(&mut reader, file_len)?;
        let header = loop {
            let header = header_at(&mut reader, file_len, offset)?
                .ok_or_else(|| "wavpack audio block not found".to_owned())?;
            if header.block_samples > 0 {
                break header;
            }
            offset += header.block_len() as u64;
        };
        if header.block_index != 0 {
            return Err("wavpack stream must start at frame zero".into());
        }
        let total_frames = match header.total_samples {
            Some(total) => total,
            None => total_frames_from_headers(&mut reader, file_len, offset)?,
        };
        let mut state = Self {
            info: player_info {
                sample_rate: 0,
                channels: 0,
                duration_ms: 0,
            },
            metadata: player_metadata::default(),
            position_frames: 0,
            reader,
            file_len,
            first_offset: offset,
            next_offset: offset,
            total_frames,
            expected_frame: 0,
            version: header.version,
            bits_per_sample: header.flags.bytes_per_sample() * 8,
            is_float: header.flags.is_float(),
            block: Vec::new(),
            pending: Vec::new(),
            pending_start: 0,
            pending_offset: 0,
        };
        state.decode_at(offset, header, 0)?;
        state.info.duration_ms =
            (u128::from(total_frames) * 1000 / u128::from(state.info.sample_rate)) as u64;
        Ok(state)
    }

    fn decode_at(
        &mut self,
        offset: u64,
        header: BlockHeader,
        expected_frame: u64,
    ) -> Result<(), String> {
        let end_frame = header.block_index + u64::from(header.block_samples);
        if header.block_index != expected_frame || end_frame > self.total_frames {
            return Err("inconsistent wavpack frame range".into());
        }
        if header.version != self.version
            || header.flags.bytes_per_sample() * 8 != self.bits_per_sample
            || header.flags.is_float() != self.is_float
        {
            return Err("wavpack stream parameters changed".into());
        }
        self.block
            .reserve_exact(header.block_len().saturating_sub(self.block.len()));
        self.block.resize(header.block_len(), 0);
        self.reader
            .seek(SeekFrom::Start(offset))
            .and_then(|_| self.reader.read_exact(&mut self.block))
            .map_err(|e| format!("wavpack block read: {e}"))?;
        let decoded = wavicle::decode_stream(&self.block)
            .map_err(|e| format!("wavpack block decode: {e}"))?;
        if !(1..=2).contains(&decoded.channels)
            || !(1..=384_000).contains(&decoded.sample_rate)
            || decoded.samples.len() != header.block_samples as usize * decoded.channels as usize
        {
            return Err("unsupported wavpack stream parameters".into());
        }
        if self.info.sample_rate == 0 {
            self.info.sample_rate = decoded.sample_rate;
            self.info.channels = decoded.channels as u16;
        } else if decoded.sample_rate != self.info.sample_rate
            || decoded.channels != u32::from(self.info.channels)
        {
            return Err("wavpack stream parameters changed".into());
        }
        let scale = (1u64 << decoded.bits_per_sample.saturating_sub(1).min(31)) as f32;
        self.pending.clear();
        self.pending.reserve_exact(decoded.samples.len());
        self.pending
            .extend(decoded.samples.into_iter().map(|sample| {
                let value = if decoded.is_float {
                    f32::from_bits(sample as u32)
                } else {
                    sample as f32 / scale
                };
                if value.is_finite() {
                    value.clamp(-1.0, 1.0)
                } else {
                    0.0
                }
            }));
        self.pending_start = header.block_index;
        self.pending_offset = 0;
        self.expected_frame = end_frame;
        self.next_offset = offset + header.block_len() as u64;
        Ok(())
    }

    pub fn read(&mut self, output: &mut [f32]) -> Result<usize, String> {
        while self.pending_offset >= self.pending.len() {
            if self.expected_frame >= self.total_frames {
                return Ok(0);
            }
            let header = header_at(&mut self.reader, self.file_len, self.next_offset)?
                .ok_or_else(|| "truncated wavpack stream".to_owned())?;
            if header.block_samples == 0 {
                self.next_offset += header.block_len() as u64;
                continue;
            }
            self.decode_at(self.next_offset, header, self.expected_frame)?;
        }
        let channels = usize::from(self.info.channels);
        let samples =
            (self.pending.len() - self.pending_offset).min(output.len()) / channels * channels;
        output[..samples]
            .copy_from_slice(&self.pending[self.pending_offset..self.pending_offset + samples]);
        self.pending_offset += samples;
        let frames = samples / channels;
        self.position_frames += frames as u64;
        Ok(frames)
    }

    pub fn seek(&mut self, milliseconds: u64) -> Result<(), String> {
        let target = if self.info.duration_ms > 0 && milliseconds >= self.info.duration_ms {
            self.total_frames
        } else {
            (u128::from(milliseconds) * u128::from(self.info.sample_rate) / 1000)
                .min(u128::from(self.total_frames)) as u64
        };
        if target == self.total_frames {
            self.pending.clear();
            self.pending_offset = 0;
            self.expected_frame = self.total_frames;
            self.position_frames = target;
            return Ok(());
        }
        let pending_frames = self.pending.len() / usize::from(self.info.channels);
        if target >= self.pending_start && target < self.pending_start + pending_frames as u64 {
            self.pending_offset =
                (target - self.pending_start) as usize * usize::from(self.info.channels);
            self.position_frames = target;
            return Ok(());
        }
        let (mut offset, mut expected) = if target >= self.expected_frame {
            (self.next_offset, self.expected_frame)
        } else {
            (self.first_offset, 0)
        };
        loop {
            let header = header_at(&mut self.reader, self.file_len, offset)?
                .ok_or_else(|| "wavpack seek target missing".to_owned())?;
            if header.block_samples > 0 {
                if header.block_index != expected {
                    return Err("non-contiguous wavpack blocks".into());
                }
                let end = expected + u64::from(header.block_samples);
                if target < end {
                    self.decode_at(offset, header, expected)?;
                    self.pending_offset =
                        (target - expected) as usize * usize::from(self.info.channels);
                    self.position_frames = target;
                    return Ok(());
                }
                expected = end;
            }
            offset += header.block_len() as u64;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        fs,
        path::PathBuf,
        sync::atomic::{AtomicU64, Ordering},
    };

    const FIXTURE: &[u8] = include_bytes!("../tests/fixtures/wavpack_stereo.wv");
    static NEXT_FILE: AtomicU64 = AtomicU64::new(0);

    struct TestFile(PathBuf);

    impl TestFile {
        fn new(bytes: &[u8]) -> Self {
            let path = std::env::temp_dir().join(format!(
                "crystune-wavpack-{}-{}.wv",
                std::process::id(),
                NEXT_FILE.fetch_add(1, Ordering::Relaxed)
            ));
            fs::write(&path, bytes).unwrap();
            Self(path)
        }

        fn open(&self) -> Result<WavPackState, String> {
            WavPackState::open(self.0.to_str().unwrap())
        }
    }

    impl Drop for TestFile {
        fn drop(&mut self) {
            fs::remove_file(&self.0).unwrap();
        }
    }

    fn expected_sample(frame: usize) -> f32 {
        (((frame % 64) as i32 - 32) * 64) as f32 / 32768.0
    }

    #[test]
    fn wavpack_streams_all_samples_and_seeks_across_blocks() {
        let file = TestFile::new(FIXTURE);
        let mut decoder = file.open().unwrap();
        assert_eq!(decoder.info.duration_ms, 1000);
        let mut pcm = [0.0f32; 8192];
        let mut frame = 0;
        loop {
            let count = decoder.read(&mut pcm).unwrap();
            if count == 0 {
                break;
            }
            let (stereo, _) = pcm[..count * 2].as_chunks::<2>();
            for (offset, &[left, right]) in stereo.iter().enumerate() {
                assert_eq!(left, expected_sample(frame + offset));
                assert_eq!(right, -expected_sample(frame + offset));
            }
            frame += count;
        }
        assert_eq!(frame, 44100);
        for milliseconds in [0, 499, 500, 501, 999, 1] {
            decoder.seek(milliseconds).unwrap();
            let frame = (milliseconds * 44100 / 1000) as usize;
            assert_eq!(decoder.position_frames, frame as u64);
            assert_eq!(decoder.read(&mut pcm[..2]).unwrap(), 1);
            assert_eq!(pcm[0], expected_sample(frame));
            assert_eq!(pcm[1], -expected_sample(frame));
        }
        for milliseconds in [1000, 1001, u64::MAX] {
            decoder.seek(milliseconds).unwrap();
            assert_eq!(decoder.position_frames, 44100);
            assert_eq!(decoder.read(&mut pcm).unwrap(), 0);
        }
        decoder.seek(0).unwrap();
        assert_eq!(decoder.read(&mut pcm[..2]).unwrap(), 1);
        assert_eq!(pcm[0], expected_sample(0));
    }

    #[test]
    fn wavpack_open_does_not_decode_later_blocks() {
        let mut bytes = FIXTURE.to_vec();
        let next = BlockHeader::parse(&bytes).unwrap().block_len();
        bytes[next + 28] ^= 1;
        let file = TestFile::new(&bytes);
        let mut decoder = file.open().unwrap();
        let mut pcm = vec![0.0; 22050 * 2];
        assert_eq!(decoder.read(&mut pcm).unwrap(), 22050);
        assert_eq!(pcm[0], expected_sample(0));
        assert!(decoder.read(&mut pcm).is_err());
        decoder.seek(0).unwrap();
        assert_eq!(decoder.read(&mut pcm[..2]).unwrap(), 1);
        assert_eq!(pcm[0], expected_sample(0));
        assert!(decoder.seek(750).is_err());
        decoder.seek(0).unwrap();
        assert_eq!(decoder.read(&mut pcm).unwrap(), 22050);
        assert!(decoder.read(&mut pcm).is_err());
    }

    #[test]
    fn wavpack_retains_one_block_for_long_stream_and_seek() {
        let first = BlockHeader::parse(FIXTURE).unwrap();
        let mut bytes = Vec::new();
        let repeats = 128u32;
        let total_frames = repeats * first.block_samples;
        for index in 0..repeats {
            let mut block = FIXTURE[..first.block_len()].to_vec();
            block[12..16].copy_from_slice(&total_frames.to_le_bytes());
            block[16..20].copy_from_slice(&(index * first.block_samples).to_le_bytes());
            bytes.extend_from_slice(&block);
        }
        let file = TestFile::new(&bytes);
        drop(bytes);
        let mut decoder = file.open().unwrap();
        assert_eq!(decoder.info.duration_ms, 64_000);
        let mut pcm = [0.0f32; 8192];
        let mut frames = 0;
        loop {
            let count = decoder.read(&mut pcm).unwrap();
            if count == 0 {
                break;
            }
            frames += count;
            assert!(decoder.block.capacity() + decoder.pending.capacity() * 4 < 1024 * 1024);
        }
        assert_eq!(frames as u32, total_frames);
        decoder.seek(63_750).unwrap();
        assert_eq!(decoder.read(&mut pcm[..2]).unwrap(), 1);
        assert_eq!(pcm[0], expected_sample(11025));
        assert!(decoder.block.capacity() + decoder.pending.capacity() * 4 < 1024 * 1024);
    }

    #[test]
    fn wavpack_handles_id3_prefix_unknown_length_and_footer() {
        let mut bytes = b"ID3\x04\x00\x00\x00\x00\x00\x04test".to_vec();
        let offset = bytes.len();
        bytes.extend_from_slice(FIXTURE);
        bytes[offset + 12..offset + 16].copy_from_slice(&u32::MAX.to_le_bytes());
        let file = TestFile::new(&bytes);
        let mut decoder = file.open().unwrap();
        assert_eq!(decoder.info.duration_ms, 1000);
        decoder.seek(750).unwrap();
        let mut pcm = [0.0f32; 2];
        assert_eq!(decoder.read(&mut pcm).unwrap(), 1);
        assert_eq!(pcm[0], expected_sample(33075));
    }

    #[test]
    fn wavpack_rejects_invalid_size_before_allocation() {
        for invalid in [0, 23, MAX_BLOCK_SIZE, u32::MAX] {
            let mut bytes = FIXTURE[..HEADER_LEN].to_vec();
            bytes[4..8].copy_from_slice(&invalid.to_le_bytes());
            let file = TestFile::new(&bytes);
            assert!(file.open().is_err());
        }
        let first = BlockHeader::parse(FIXTURE).unwrap();
        let file = TestFile::new(&FIXTURE[..first.block_len() - 1]);
        assert!(file.open().is_err());
        for invalid in [wavicle::format::MAX_BLOCK_SAMPLES + 1, u32::MAX] {
            let mut bytes = FIXTURE.to_vec();
            bytes[20..24].copy_from_slice(&invalid.to_le_bytes());
            let file = TestFile::new(&bytes);
            assert!(file.open().is_err());
        }
    }

    #[test]
    fn wavpack_duration_seek_ends_fractional_millisecond_stream() {
        let mut bytes = FIXTURE.to_vec();
        let mut offset = 0;
        while &bytes[offset..offset + 4] == b"wvpk" {
            let header = BlockHeader::parse(&bytes[offset..]).unwrap();
            let flags = (header.flags.0 & !(0xf << 23)) | (10 << 23);
            bytes[offset + 24..offset + 28].copy_from_slice(&flags.to_le_bytes());
            offset += header.block_len();
        }
        let file = TestFile::new(&bytes);
        let mut decoder = file.open().unwrap();
        assert_eq!(decoder.info.sample_rate, 48000);
        assert_eq!(decoder.info.duration_ms, 918);
        decoder.seek(decoder.info.duration_ms).unwrap();
        assert_eq!(decoder.position_frames, 44100);
        assert_eq!(decoder.read(&mut [0.0; 2]).unwrap(), 0);
        decoder.seek(917).unwrap();
        assert_eq!(decoder.read(&mut [0.0; 2]).unwrap(), 1);
    }
}
