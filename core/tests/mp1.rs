//! Exercise MPEG Layer I through the public decoder, without platform fallback.

use crystune_core::*;
use std::{ffi::CString, fs, io::Write, path::PathBuf, ptr};

struct Track {
    path: PathBuf,
    handle: *mut player_handle,
    channels: usize,
}

impl Drop for Track {
    fn drop(&mut self) {
        unsafe { player_core_close(self.handle) };
        let _ = fs::remove_file(&self.path);
    }
}

impl Track {
    fn open(kbps: usize, channels: usize) -> Self {
        assert!(matches!(channels, 1 | 2));
        // MPEG-1 Layer I, 48 kHz, no CRC or padding. Each 384-sample frame
        // lasts 8 ms, so its byte length equals the bit rate in kb/s.
        let mut frame = vec![0u8; kbps];
        let mode = if channels == 1 { 0xc0 } else { 0x00 };
        let bitrate_index = (kbps / 32) as u8;
        frame[..4].copy_from_slice(&[0xff, 0xff, (bitrate_index << 4) | 0x04, mode]);

        // Each channel has 32 four-bit allocation entries. Only the first
        // channel's lowest subband is active. A six-bit scale factor (initially 11)
        // and twelve alternating four-bit samples (13, 1) follow immediately.
        frame[4] = 0x30;
        let data = 4 + 16 * channels;
        frame[data..data + 7].copy_from_slice(&[0x2f, 0x47, 0x47, 0x47, 0x47, 0x47, 0x44]);

        // Vary the gain so a seek to the wrong frame changes the waveform.
        // The low two bits of this byte belong to the first sample.
        let mut stream = frame.repeat(125);
        for (index, packet) in stream.chunks_exact_mut(kbps).enumerate() {
            packet[data] += ((index % 7) as u8) << 2;
        }

        let path = std::env::temp_dir().join(format!(
            "crystune-{}-{:?}.mp1",
            std::process::id(),
            std::thread::current().id()
        ));
        let name = CString::new(path.to_str().unwrap()).unwrap();
        let mut file = fs::File::create_new(&path).unwrap();
        let mut track = Self {
            path,
            handle: ptr::null_mut(),
            channels,
        };
        file.write_all(&stream).unwrap();
        drop(file);
        unsafe {
            assert_eq!(player_core_open(name.as_ptr(), &mut track.handle), 0);
            let mut info = player_info {
                channels: 0,
                sample_rate: 0,
                duration_ms: 0,
            };
            assert_eq!(player_core_info(track.handle, &mut info), 0);
            assert_eq!(
                (info.channels as usize, info.sample_rate),
                (channels, 48_000)
            );
            assert_eq!(info.duration_ms, 1_000);
        }
        track
    }

    fn decode(&mut self) -> Vec<f32> {
        // A request smaller than a full MP1 frame exercises pending samples.
        let mut block = [0.0; 257 * 2];
        let mut pcm = Vec::new();
        loop {
            let n = unsafe { player_core_read_f32(self.handle, block.as_mut_ptr(), 257) };
            assert!(
                n >= 0,
                "decode failed at frame {}: {n}",
                pcm.len() / self.channels
            );
            if n == 0 {
                return pcm;
            }
            pcm.extend_from_slice(&block[..n as usize * self.channels]);
            assert!(pcm.len() <= 48_000 * self.channels);
        }
    }
}

#[test]
fn mono_mp1_decodes_to_pcm() {
    for kbps in [96, 128, 192, 320] {
        let pcm = Track::open(kbps, 1).decode();
        assert_eq!(pcm.len(), 48_000, "{kbps} kb/s");
        assert!(pcm.iter().all(|s| s.is_finite()));
        // Compare peak and whole-stream RMS with FFmpeg, allowing rounding.
        let peak = pcm.iter().map(|s| s.abs()).fold(0.0, f32::max);
        let rms = (pcm.iter().map(|s| s * s).sum::<f32>() / pcm.len() as f32).sqrt();
        assert!((peak - 0.1782).abs() < 0.001, "{kbps} kb/s: {peak}");
        assert!((rms - 0.07693).abs() < 0.001, "{kbps} kb/s: {rms}");
    }
}

#[test]
fn mono_mp1_seeks_within_a_frame_after_eof() {
    let mut track = Track::open(160, 1);
    let full = track.decode();
    assert_eq!(full.len(), 48_000);

    // 500 ms falls halfway through a frame. Reopen at EOF and discard
    // exactly the 192 samples preceding the target in that frame.
    let mut ms = 0;
    unsafe {
        assert_eq!(player_core_seek_ms(track.handle, 500), 0);
        assert_eq!(player_core_position_ms(track.handle, &mut ms), 0);
    }
    assert_eq!(ms, 500);
    let tail = track.decode();
    assert_eq!(tail.len(), 24_000);
    // Allow two frames for the synthesis filter to rebuild its history.
    assert!(tail
        .iter()
        .zip(&full[24_000..])
        .skip(2 * 384)
        .all(|(a, b)| (a - b).abs() < 1e-5));
}

#[test]
fn stereo_mp1_keeps_channels_separate() {
    let pcm = Track::open(192, 2).decode();
    assert_eq!(pcm.len(), 96_000);
    assert!(pcm.iter().step_by(2).any(|s| s.abs() > 0.1));
    assert!(pcm.iter().skip(1).step_by(2).all(|&s| s == 0.0));
}
