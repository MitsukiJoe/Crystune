//! Bounded, in-memory reader for Windows release assets. Paths never reach the filesystem.

use rawzip::{CompressionMethod, ZipArchive};
use std::{ffi::c_void, slice, str};

const MAX_ARCHIVE: usize = 32 * 1024 * 1024;
const MAX_EXE: usize = 24 * 1024 * 1024;

fn extract(bytes: &[u8], version: &str) -> Option<Vec<u8>> {
    let archive = ZipArchive::from_slice(bytes).ok()?;
    let mut entries = archive.entries();
    let mut executable = None;
    let root = format!("Crystune-{version}-windows-x64/");
    let mut count = 0;
    while let Some(entry) = entries.next_entry().ok()? {
        count += 1;
        let name = str::from_utf8(entry.file_path().as_bytes())
            .ok()?
            .replace('\\', "/");
        let relative = name.strip_prefix(&root)?;
        if count > 64
            || relative.contains([':', '\0'])
            || relative.split('/').any(|part| matches!(part, "." | ".."))
            || relative.starts_with('/')
        {
            return None;
        }
        // Only the executable is installed. Never extract an archive-supplied
        // pathname, overwrite a user's documents, or unpack the nested source ZIP.
        if !relative.to_ascii_lowercase().ends_with(".exe") {
            continue;
        }
        if executable.is_some()
            || relative != "Crystune.exe"
            || entry.is_dir()
            || !matches!((entry.external_attributes() >> 16) & 0o170000, 0 | 0o100000)
            || entry.flags().is_encrypted()
            || entry.flags().is_masked()
        {
            return None;
        }
        let item = archive.get_entry(entry.wayfinder()).ok()?;
        let header = item.local_header();
        let size = usize::try_from(entry.uncompressed_size_hint()).ok()?;
        if !(1..=MAX_EXE).contains(&size)
            || header.file_path().as_bytes() != entry.file_path().as_bytes()
            || header.compression_method() != entry.compression_method()
            || header.flags().is_encrypted()
            || header.flags().is_masked()
        {
            return None;
        }
        let data = match entry.compression_method() {
            CompressionMethod::STORE if item.data().len() == size => item.data().to_vec(),
            CompressionMethod::DEFLATE => {
                miniz_oxide::inflate::decompress_to_vec_with_limit(item.data(), size).ok()?
            }
            _ => return None,
        };
        if data.len() != size || rawzip::crc32(&data) != entry.crc32() {
            return None;
        }
        executable = Some(data);
    }
    executable
}

/// # Safety
/// Input spans must stay readable for this call. The callback consumes the
/// borrowed executable synchronously and must not unwind across the ABI.
#[no_mangle]
pub unsafe extern "C" fn crystune_read_update_exe(
    data: *const u8,
    size: usize,
    version: *const u8,
    version_len: usize,
    context: *mut c_void,
    receive: Option<extern "C" fn(*mut c_void, *const u8, usize) -> bool>,
) -> bool {
    if data.is_null()
        || version.is_null()
        || !(1..=MAX_ARCHIVE).contains(&size)
        || !(1..=64).contains(&version_len)
    {
        return false;
    }
    let bytes = unsafe { slice::from_raw_parts(data, size) };
    let version = unsafe { slice::from_raw_parts(version, version_len) };
    let (Ok(version), Some(receive)) = (str::from_utf8(version), receive) else {
        return false;
    };
    extract(bytes, version).is_some_and(|exe| receive(context, exe.as_ptr(), exe.len()))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    fn zip(files: &[&str]) -> Vec<u8> {
        let mut writer = rawzip::ZipArchiveWriter::new(Vec::new());
        for &name in files {
            let (mut entry, config) = writer.new_file(name).start().unwrap();
            let mut data = config.wrap(&mut entry);
            data.write_all(b"test payload").unwrap();
            let (_, descriptor) = data.finish().unwrap();
            entry.finish(descriptor).unwrap();
        }
        writer.finish().unwrap()
    }

    #[test]
    fn only_one_expected_executable_is_accepted() {
        let name = "Crystune-1.2.3-windows-x64/Crystune.exe";
        let good = zip(&[name, "Crystune-1.2.3-windows-x64/README.md"]);
        assert_eq!(extract(&good, "1.2.3").unwrap(), b"test payload");
        assert!(extract(&good, "1.2.4").is_none());
        assert!(extract(&zip(&[name, name]), "1.2.3").is_none());
        assert!(extract(&zip(&[name, "other/Crystune.exe"]), "1.2.3").is_none());
        for other in [
            "../doc",
            "/etc",
            "c:doc",
            "docs\\..\\doc",
            "CRYSTUNE.EXE",
            "other.exe",
        ] {
            let path = format!("Crystune-1.2.3-windows-x64/{other}");
            // A normal ZIP writer sanitizes traversal. Inject the test bytes
            // after writing so both headers contain the exact candidate path.
            let placeholder = "x".repeat(path.len());
            let mut invalid = zip(&[name, &placeholder]);
            for _ in 0..2 {
                let offset = invalid
                    .windows(path.len())
                    .position(|w| w == placeholder.as_bytes())
                    .unwrap();
                invalid[offset..offset + path.len()].copy_from_slice(path.as_bytes());
            }
            assert!(extract(&invalid, "1.2.3").is_none(), "{path}");
        }
        let mut mismatched = good.clone();
        let path = mismatched
            .windows(name.len())
            .position(|w| w == name.as_bytes())
            .unwrap();
        mismatched[path + 1] ^= 1;
        assert!(extract(&mismatched, "1.2.3").is_none());
        assert!(extract(&good[..good.len() / 2], "1.2.3").is_none());
        let mut damaged = good;
        let offset = damaged
            .windows(12)
            .position(|w| w == b"test payload")
            .unwrap();
        damaged[offset] ^= 1;
        assert!(extract(&damaged, "1.2.3").is_none());
    }
}
