//! Exercise the real C reader and seek table without allocating a large fixture.
use super::*;

const FIXTURE: &[u8] = include_bytes!("../tests/fixtures/musepack_sv8.mpc");

struct VirtualFile {
    head: Vec<u8>,
    tail: Vec<u8>,
    tail_start: usize,
    pos: usize,
    reached_tail: bool,
    invalid_read: Option<i32>,
    invalid_tell: bool,
}

impl VirtualFile {
    fn fixture() -> Self {
        Self {
            head: FIXTURE.to_vec(),
            tail: vec![],
            tail_start: FIXTURE.len(),
            pos: 0,
            reached_tail: false,
            invalid_read: None,
            invalid_tell: false,
        }
    }

    fn open(&mut self) -> *mut CrystuneMpc {
        MPC_INIT.call_once(|| unsafe { crystune_mpc_global_init() });
        let callbacks = CrystuneMpcCallbacks {
            read,
            seek,
            tell,
            get_size,
            ctx: ptr::from_mut(self).cast(),
        };
        let mut decoder = ptr::null_mut();
        let status = unsafe { crystune_mpc_open_callbacks(&callbacks, &mut decoder) };
        assert_eq!(status, 0);
        assert!(!decoder.is_null());
        decoder
    }
}

extern "C" fn read(ctx: *mut c_void, output: *mut u8, bytes: i32) -> i32 {
    let f = unsafe { &mut *ctx.cast::<VirtualFile>() };
    if let Some(result) = f.invalid_read {
        return result;
    }
    let count = (bytes as usize).min(f.tail_start + f.tail.len() - f.pos);
    let dst = unsafe { std::slice::from_raw_parts_mut(output, count) };
    for (offset, byte) in dst.iter_mut().enumerate() {
        let pos = f.pos + offset;
        *byte = if pos >= f.tail_start {
            f.tail[pos - f.tail_start]
        } else {
            f.head.get(pos).copied().unwrap_or_default()
        };
    }
    f.pos += count;
    count as i32
}

extern "C" fn seek(ctx: *mut c_void, offset: i32) -> i32 {
    if offset < 0 || offset > get_size(ctx) {
        return 0;
    }
    let f = unsafe { &mut *ctx.cast::<VirtualFile>() };
    f.pos = offset as usize;
    f.reached_tail |= f.pos == f.tail_start;
    1
}

extern "C" fn tell(ctx: *mut c_void) -> i32 {
    let f = unsafe { &*ctx.cast::<VirtualFile>() };
    if f.invalid_tell {
        -1
    } else {
        f.pos as i32
    }
}

extern "C" fn get_size(ctx: *mut c_void) -> i32 {
    let f = unsafe { &*ctx.cast::<VirtualFile>() };
    (f.tail_start + f.tail.len()) as i32
}

#[test]
fn native_seek_crosses_the_32_bit_bit_offset_limit() {
    // Move the fixture's audio and seek table by 2^29 bytes. SO is a byte
    // displacement from offset 37. ST stores a 4-bit exponent then a byte offset.
    let mut f = VirtualFile::fixture();
    assert_eq!(&FIXTURE[45..47], b"AP");
    assert_eq!(&FIXTURE[5341..5343], b"ST");
    f.head.truncate(49);
    f.head[40..45].copy_from_slice(&[0x82, 0x80, 0x80, 0xa9, 0x38]);
    f.tail_start = (1 << 29) + 45;
    f.tail.extend_from_slice(&FIXTURE[45..5341]);
    f.tail
        .extend_from_slice(b"ST\x0a\x01\x18\x28\x08\x08\x02\xd0SE\x03");
    let decoder = f.open();
    let mut pcm = [0.0; 512];
    unsafe {
        let status = crystune_mpc_seek(decoder, 22_050);
        let read = if f.reached_tail && status == 0 {
            crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 256)
        } else {
            0
        };
        crystune_mpc_close(decoder);
        assert_eq!(status, 0);
        assert!(f.reached_tail);
        assert_eq!(read, 256);
    }
    assert!(pcm.iter().any(|sample| sample.abs() > 0.0001));
    // Moving the audio block must not move the playhead within the music.
    let mut reference = VirtualFile::fixture();
    let decoder = reference.open();
    let mut expected = [0.0; 512];
    unsafe {
        assert_eq!(crystune_mpc_seek(decoder, 22_050), 0);
        assert_eq!(
            crystune_mpc_read_f32(decoder, expected.as_mut_ptr(), 256),
            256
        );
        crystune_mpc_close(decoder);
    }
    assert_eq!(pcm, expected);
}

#[test]
fn valid_stream_reaches_stable_eof_and_can_seek_again() {
    let mut f = VirtualFile::fixture();
    let decoder = f.open();
    let mut pcm = [0.0; 2048];
    unsafe {
        let total = crystune_mpc_total_samples(decoder);
        let mut decoded = 0;
        loop {
            let count = crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 1024);
            assert!((0..=1024).contains(&count));
            if count == 0 {
                break;
            }
            decoded += count as u64;
            assert!(decoded <= total);
        }
        assert_eq!(decoded, total);
        assert_eq!(crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 1024), 0);
        assert_eq!(crystune_mpc_seek(decoder, 0), 0);
        assert_eq!(crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 1024), 1024);
        crystune_mpc_close(decoder);
    }
}

#[test]
fn failed_tell_does_not_become_a_valid_bit_offset() {
    let mut f = VirtualFile::fixture();
    let decoder = f.open();
    f.invalid_tell = true;
    unsafe {
        let status = crystune_mpc_seek(decoder, 22_050);
        crystune_mpc_close(decoder);
        assert!(status < 0);
    }
}

#[test]
fn read_errors_are_distinct_from_eof_and_do_not_resume_from_stale_bytes() {
    for result in [-1, i32::MAX] {
        let mut f = VirtualFile::fixture();
        let decoder = f.open();
        f.invalid_read = Some(result);
        let mut pcm = [0.0; 512];
        unsafe {
            let read = crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 256);
            f.invalid_read = None;
            let retry = crystune_mpc_read_f32(decoder, pcm.as_mut_ptr(), 256);
            crystune_mpc_close(decoder);
            assert!(read < 0);
            assert!(retry < 0);
        }
    }
}
