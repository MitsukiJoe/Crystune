//! Crystune's shared, deliberately small decoding core.
//!
//! The C ABI is intentionally tiny so the native Windows and macOS frontends
//! can use the same decoder without sharing UI or audio-device code.

use std::{
    borrow::Cow,
    ffi::CStr,
    fs::File,
    io::{BufReader, Read, Seek, SeekFrom},
    os::raw::{c_char, c_int, c_void},
    ptr,
    sync::{LazyLock, Mutex, Once},
};

use symphonia::core::{
    audio::{Audio, GenericAudioBufferRef},
    codecs::audio::{
        well_known::{CODEC_ID_AAC, CODEC_ID_ADPCM_IMA_WAV, CODEC_ID_ADPCM_MS},
        AudioDecoder, AudioDecoderOptions,
    },
    codecs::registry::CodecRegistry,
    common::Limit,
    errors::Error,
    formats::{
        probe::Hint, well_known::FORMAT_ID_ISOMP4, Attachment, FileAttachment, FormatReader,
        SeekMode, SeekTo, TrackType,
    },
    io::MediaSourceStream,
    meta::{
        ChapterGroup, ChapterGroupItem, MetadataContainer, MetadataOptions, MetadataRevision,
        StandardTag, StandardVisualKey, Tag, Visual,
    },
    units::{Time, TimeBase, Timestamp},
};
use symphonia_adapter_libopus::OpusDecoder;

mod mp4_edit;
mod wavpack;

// Compile the Windows-only ZIP reader into the existing static library so the
// player needs neither a second Rust runtime nor an external extraction tool.
#[cfg(windows)]
#[path = "../../platform/windows/update_zip.rs"]
mod update_zip;
use wavpack::WavPackState;

struct SymphoniaState {
    path: String,
    // FormatReader::metadata needs mutable access even for a read-only
    // C artwork query. Audio reads and seeks have exclusive access and
    // use get_mut(), which never acquires the lock.
    format: Mutex<Box<dyn FormatReader>>,
    decoder: Box<dyn AudioDecoder>,
    track_id: u32,
    info: player_info,
    metadata: player_metadata,
    packet_artwork: Vec<u8>,
    chapters: Vec<PlayerChapterData>,
    // Unconsumed frame indices in AudioDecoder::last_decoded().
    pending: std::ops::Range<usize>,
    position_frames: u64,
    seek_skip_frames: u64,
    time_base: Option<TimeBase>,
    presentation: Option<mp4_edit::Presentation>,
    sequential_seek: bool,
    eof: bool,
}

struct PlayerChapterData {
    start_ms: u64,
    end_ms: u64,
    title: String,
}

struct TtaState {
    file: File,
    file_len: u64,
    audio_offset: u64,
    header: oxideav_tta::StreamHeader,
    frames: Vec<oxideav_tta::FrameDescriptor>,
    seek_table_crc_ok: bool,
    frame_buf: Vec<u8>,
    info: player_info,
    metadata: player_metadata,
    pending: Vec<f32>,
    pending_offset: usize,
    position_frames: u64,
    current_frame: usize,
    seek_skip_frames: u64,
    eof: bool,
}

struct MpcFileReader {
    reader: BufReader<File>,
    len: i32,
}

struct MusepackState {
    path: String,
    _reader: Box<MpcFileReader>,
    decoder: *mut CrystuneMpc,
    info: player_info,
    metadata: player_metadata,
}

struct ApeState {
    decoder: ape_decoder::ApeDecoder<File>,
    info: player_info,
    metadata: player_metadata,
    pending: Vec<f32>,
    pending_offset: usize,
    position_frames: u64,
    current_frame: u32,
    seek_skip_frames: u64,
    eof: bool,
}

enum DecoderState {
    Symphonia(SymphoniaState),
    Tta(TtaState),
    WavPack(WavPackState),
    Musepack(MusepackState),
    Ape(Box<ApeState>),
}

#[repr(C)]
struct CrystuneMpc {
    _private: [u8; 0],
}

#[repr(C)]
struct CrystuneMpcCallbacks {
    read: extern "C" fn(ctx: *mut c_void, output: *mut u8, bytes: i32) -> i32,
    seek: extern "C" fn(ctx: *mut c_void, offset: i32) -> i32,
    tell: extern "C" fn(ctx: *mut c_void) -> i32,
    get_size: extern "C" fn(ctx: *mut c_void) -> i32,
    ctx: *mut c_void,
}

extern "C" {
    fn crystune_mpc_global_init();
    fn crystune_mpc_open_callbacks(
        callbacks: *const CrystuneMpcCallbacks,
        out: *mut *mut CrystuneMpc,
    ) -> c_int;
    fn crystune_mpc_close(decoder: *mut CrystuneMpc);
    fn crystune_mpc_sample_rate(decoder: *const CrystuneMpc) -> u32;
    fn crystune_mpc_channels(decoder: *const CrystuneMpc) -> u16;
    fn crystune_mpc_total_samples(decoder: *const CrystuneMpc) -> u64;
    fn crystune_mpc_position(decoder: *const CrystuneMpc) -> u64;
    fn crystune_mpc_read_f32(decoder: *mut CrystuneMpc, output: *mut f32, frames: u32) -> i32;
    fn crystune_mpc_seek(decoder: *mut CrystuneMpc, frame: u64) -> c_int;
}

extern "C" fn mpc_cb_read(ctx: *mut c_void, output: *mut u8, bytes: i32) -> i32 {
    if ctx.is_null() || output.is_null() || bytes < 0 {
        return -1;
    }
    let state = unsafe { &mut *ctx.cast::<MpcFileReader>() };
    let buf = unsafe { std::slice::from_raw_parts_mut(output, bytes as usize) };
    let mut read_total = 0usize;
    while read_total < buf.len() {
        match state.reader.read(&mut buf[read_total..]) {
            Ok(0) => break,
            Ok(n) => read_total += n,
            Err(e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => return -1,
        }
    }
    i32::try_from(read_total).unwrap_or(-1)
}

extern "C" fn mpc_cb_seek(ctx: *mut c_void, offset: i32) -> i32 {
    if ctx.is_null() || offset < 0 || offset > unsafe { (*ctx.cast::<MpcFileReader>()).len } {
        return 0;
    }
    let state = unsafe { &mut *ctx.cast::<MpcFileReader>() };
    i32::from(state.reader.seek(SeekFrom::Start(offset as u64)).is_ok())
}

extern "C" fn mpc_cb_tell(ctx: *mut c_void) -> i32 {
    if ctx.is_null() {
        return -1;
    }
    let state = unsafe { &mut *ctx.cast::<MpcFileReader>() };
    state
        .reader
        .stream_position()
        .ok()
        .and_then(|pos| i32::try_from(pos).ok())
        .unwrap_or(-1)
}

extern "C" fn mpc_cb_get_size(ctx: *mut c_void) -> i32 {
    if ctx.is_null() {
        return -1;
    }
    unsafe { (*ctx.cast::<MpcFileReader>()).len }
}

impl Drop for MusepackState {
    fn drop(&mut self) {
        if !self.decoder.is_null() {
            unsafe { crystune_mpc_close(self.decoder) };
            self.decoder = ptr::null_mut();
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct player_info {
    pub sample_rate: u32,
    pub channels: u16,
    pub duration_ms: u64,
}

impl player_info {
    // The host configures its output format and buffer capacity once per handle.
    // Reopening the same path need not return the same physical file.
    fn same_output_format(&self, other: &Self) -> bool {
        self.channels == other.channels && self.sample_rate == other.sample_rate
    }
}

pub const PLAYER_METADATA_TEXT_CAPACITY: usize = 256;
pub const PLAYER_METADATA_GENRE_CAPACITY: usize = 128;
pub const PLAYER_METADATA_MIME_CAPACITY: usize = 64;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct player_metadata {
    pub title: [c_char; PLAYER_METADATA_TEXT_CAPACITY],
    pub artist: [c_char; PLAYER_METADATA_TEXT_CAPACITY],
    pub album: [c_char; PLAYER_METADATA_TEXT_CAPACITY],
    pub genre: [c_char; PLAYER_METADATA_GENRE_CAPACITY],
    pub artwork_media_type: [c_char; PLAYER_METADATA_MIME_CAPACITY],
    pub track_number: u32,
    pub track_total: u32,
    pub disc_number: u32,
    pub disc_total: u32,
    pub year: u16,
    pub artwork_size: u64,
}

pub const PLAYER_CHAPTER_TITLE_CAPACITY: usize = 128;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct player_chapter {
    pub start_ms: u64,
    pub end_ms: u64,
    pub title: [c_char; PLAYER_CHAPTER_TITLE_CAPACITY],
}

impl Default for player_metadata {
    fn default() -> Self {
        Self {
            title: [0; PLAYER_METADATA_TEXT_CAPACITY],
            artist: [0; PLAYER_METADATA_TEXT_CAPACITY],
            album: [0; PLAYER_METADATA_TEXT_CAPACITY],
            genre: [0; PLAYER_METADATA_GENRE_CAPACITY],
            artwork_media_type: [0; PLAYER_METADATA_MIME_CAPACITY],
            track_number: 0,
            track_total: 0,
            disc_number: 0,
            disc_total: 0,
            year: 0,
            artwork_size: 0,
        }
    }
}

#[repr(C)]
pub struct player_handle {
    state: DecoderState,
}

fn duration_to_ms(
    time_base: Option<TimeBase>,
    duration: Option<symphonia::core::units::Duration>,
) -> u64 {
    match (time_base, duration) {
        (Some(base), Some(duration)) => {
            let millis = u128::from(duration.get())
                .saturating_mul(u128::from(base.numer.get()))
                .saturating_mul(1_000)
                / u128::from(base.denom.get());
            millis.min(u128::from(u64::MAX)) as u64
        }
        _ => 0,
    }
}

fn open_inner(path: &CStr) -> Result<player_handle, String> {
    let path = path.to_str().map_err(|_| "path is not UTF-8".to_owned())?;
    open_path(path)
}

fn is_cjk_char(c: char) -> bool {
    matches!(
        c as u32,
        0x3400..=0x4DBF | 0x4E00..=0x9FFF | 0xF900..=0xFAFF | 0x20000..=0x2CEAF
    )
}

/// Repair ID3 text that claims ISO-8859-1 but actually stores GBK/GB18030 bytes.
/// Common with older Chinese tagging tools; Symphonia then yields Latin-1 mojibake.
fn repair_mislabeled_id3_text(value: &str) -> Cow<'_, str> {
    let trimmed = value.trim();
    if trimmed.is_empty() || trimmed.is_ascii() {
        return Cow::Borrowed(value);
    }
    if trimmed.chars().any(|c| c as u32 > 0xFF) {
        return Cow::Borrowed(value);
    }
    let bytes: Vec<u8> = trimmed.chars().map(|c| c as u8).collect();
    let (decoded, _, had_errors) = encoding_rs::GB18030.decode(&bytes);
    if had_errors || !decoded.chars().any(is_cjk_char) {
        return Cow::Borrowed(value);
    }
    Cow::Owned(decoded.into_owned())
}

fn copy_text<const N: usize>(output: &mut [c_char; N], value: &str) {
    output.fill(0);
    let repaired = repair_mislabeled_id3_text(value);
    let trimmed = repaired.trim();
    let mut end = trimmed.len().min(N.saturating_sub(1));
    while end > 0 && !trimmed.is_char_boundary(end) {
        end -= 1;
    }
    for (dst, src) in output.iter_mut().zip(trimmed.as_bytes()[..end].iter()) {
        *dst = *src as c_char;
    }
}

fn text_is_empty<const N: usize>(value: &[c_char; N]) -> bool {
    value[0] == 0
}

fn u64_to_u32(value: u64) -> u32 {
    value.min(u64::from(u32::MAX)) as u32
}

fn apply_tag(metadata: &mut player_metadata, tag: &Tag) {
    match tag.std.as_ref() {
        Some(StandardTag::TrackTitle(value))
        | Some(StandardTag::MovieTitle(value))
        | Some(StandardTag::CollectionTitle(value)) => copy_text(&mut metadata.title, value),
        Some(StandardTag::Artist(value)) => copy_text(&mut metadata.artist, value),
        Some(StandardTag::AlbumArtist(value)) if text_is_empty(&metadata.artist) => {
            copy_text(&mut metadata.artist, value)
        }
        Some(StandardTag::Performer(value)) if text_is_empty(&metadata.artist) => {
            copy_text(&mut metadata.artist, value)
        }
        Some(StandardTag::Album(value)) => copy_text(&mut metadata.album, value),
        Some(StandardTag::Genre(value)) => copy_text(&mut metadata.genre, value),
        Some(StandardTag::TrackNumber(value)) => metadata.track_number = u64_to_u32(*value),
        Some(StandardTag::TrackTotal(value)) => metadata.track_total = u64_to_u32(*value),
        Some(StandardTag::DiscNumber(value)) => metadata.disc_number = u64_to_u32(*value),
        Some(StandardTag::DiscTotal(value)) => metadata.disc_total = u64_to_u32(*value),
        Some(StandardTag::RecordingYear(value)) | Some(StandardTag::ReleaseYear(value)) => {
            metadata.year = *value
        }
        _ => {
            let key = tag.raw.key.trim().to_ascii_lowercase();
            let value = tag.raw.value.to_string();
            match key.as_str() {
                "title" if text_is_empty(&metadata.title) => copy_text(&mut metadata.title, &value),
                "artist" if text_is_empty(&metadata.artist) => {
                    copy_text(&mut metadata.artist, &value)
                }
                "album" if text_is_empty(&metadata.album) => copy_text(&mut metadata.album, &value),
                "genre" if text_is_empty(&metadata.genre) => copy_text(&mut metadata.genre, &value),
                _ => {}
            }
        }
    }
}

const MAX_ARTWORK_BYTES: usize = 8 * 1024 * 1024;

fn pick_visual<'a>(
    containers: impl IntoIterator<Item = &'a MetadataContainer>,
) -> Option<&'a Visual> {
    let mut fallback = None;
    for container in containers {
        for visual in &container.visuals {
            if fallback.is_none() {
                fallback = Some(visual);
            }
            if visual.usage == Some(StandardVisualKey::FrontCover) {
                return Some(visual);
            }
        }
    }
    fallback
}

fn mime_from_image_magic(data: &[u8]) -> Option<&'static str> {
    if data.starts_with(&[0xFF, 0xD8, 0xFF]) {
        Some("image/jpeg")
    } else if data.starts_with(b"\x89PNG\r\n\x1a\n") {
        Some("image/png")
    } else if data.starts_with(b"GIF87a") || data.starts_with(b"GIF89a") {
        Some("image/gif")
    } else if data.len() >= 12 && data.starts_with(b"RIFF") && &data[8..12] == b"WEBP" {
        Some("image/webp")
    } else if data.starts_with(b"BM") {
        Some("image/bmp")
    } else {
        None
    }
}

fn attachment_is_image(file: &FileAttachment) -> bool {
    if file.data.is_empty() || file.data.len() > MAX_ARTWORK_BYTES {
        return false;
    }
    if let Some(media_type) = file.media_type.as_deref() {
        let media_type = media_type.trim().to_ascii_lowercase();
        if media_type.starts_with("image/") {
            return true;
        }
    }
    mime_from_image_magic(&file.data).is_some()
}

fn attachment_cover_score(file: &FileAttachment) -> i32 {
    let name = file.name.to_ascii_lowercase();
    let desc = file
        .description
        .as_deref()
        .unwrap_or("")
        .to_ascii_lowercase();
    let mut score = 1;
    if name.contains("cover") || desc.contains("cover") {
        score += 100;
    }
    if name.contains("front") || desc.contains("front") {
        score += 40;
    }
    if name.contains("folder") || desc.contains("folder") {
        score += 20;
    }
    if let Some(media_type) = file.media_type.as_deref() {
        let media_type = media_type.to_ascii_lowercase();
        if media_type.contains("jpeg") || media_type.contains("jpg") || media_type.contains("png") {
            score += 10;
        }
    }
    score
}

fn pick_attachment_cover(format: &dyn FormatReader) -> Option<&FileAttachment> {
    format
        .attachments()
        .iter()
        .filter_map(|attachment| match attachment {
            Attachment::File(file) if attachment_is_image(file) => Some(file),
            _ => None,
        })
        .max_by_key(|file| attachment_cover_score(file))
}

fn cover_packet_candidate_ids(format: &dyn FormatReader, audio_track_id: u32) -> Vec<u32> {
    let mut preferred = Vec::new();
    let mut fallback = Vec::new();
    for track in format.tracks() {
        if track.id == audio_track_id {
            continue;
        }
        match track.track_type() {
            Some(TrackType::Audio) | Some(TrackType::Subtitle) => {}
            // Unknown codecs (e.g. Matroska V_PNG attached pic) first.
            None => preferred.push(track.id),
            Some(TrackType::Video) | Some(_) => fallback.push(track.id),
        }
    }
    if preferred.is_empty() {
        fallback
    } else {
        preferred
    }
}

fn extract_cover_from_packets(
    format: &mut dyn FormatReader,
    audio_track_id: u32,
) -> Option<(Vec<u8>, &'static str)> {
    let candidate_ids = cover_packet_candidate_ids(format, audio_track_id);
    if candidate_ids.is_empty() {
        return None;
    }

    // Jump toward the attached-pic track when possible so H.264 music videos
    // do not burn the packet budget before the PNG cover appears.
    if let Some(&pic_id) = candidate_ids.first() {
        let _ = format.seek(
            SeekMode::Coarse,
            SeekTo::Time {
                time: Time::from_millis_u64(0),
                track_id: Some(pic_id),
            },
        );
    }

    let mut checked = 0usize;
    let mut candidate_seen = 0usize;
    while checked < 64 && candidate_seen < 8 {
        match format.next_packet() {
            Ok(Some(packet)) => {
                checked += 1;
                if !candidate_ids.contains(&packet.track_id) {
                    continue;
                }
                candidate_seen += 1;
                if packet.data.is_empty() || packet.data.len() > MAX_ARTWORK_BYTES {
                    continue;
                }
                if let Some(mime) = mime_from_image_magic(&packet.data) {
                    return Some((packet.data.into_vec(), mime));
                }
            }
            Ok(None) => break,
            Err(Error::ResetRequired) => continue,
            Err(_) => break,
        }
    }
    None
}

fn rewind_audio_track(format: &mut dyn FormatReader, track_id: u32) {
    let _ = format.seek(
        SeekMode::Accurate,
        SeekTo::Time {
            time: Time::from_millis_u64(0),
            track_id: Some(track_id),
        },
    );
}

fn track_metadata(revision: &MetadataRevision, track_id: u32) -> Option<&MetadataContainer> {
    revision
        .per_track
        .iter()
        .find(|t| t.track_id == u64::from(track_id))
        .map(|t| &t.metadata)
}

fn cover_visual(revision: &MetadataRevision, track_id: u32) -> Option<&Visual> {
    pick_visual(
        track_metadata(revision, track_id)
            .into_iter()
            .chain(std::iter::once(&revision.media)),
    )
    .filter(|v| !v.data.is_empty() && v.data.len() <= MAX_ARTWORK_BYTES)
}

fn describe_artwork(output: &mut player_metadata, data: &[u8], media_type: Option<&str>) {
    if let Some(media_type) = media_type.map(str::trim).filter(|value| !value.is_empty()) {
        copy_text(&mut output.artwork_media_type, media_type);
    } else if let Some(guessed) = mime_from_image_magic(data) {
        copy_text(&mut output.artwork_media_type, guessed);
    }
    output.artwork_size = data.len() as u64;
}

fn extract_metadata(format: &mut dyn FormatReader, track_id: u32) -> (player_metadata, Vec<u8>) {
    let mut output = player_metadata::default();
    let mut artwork = Vec::new();

    {
        let mut revisions = format.metadata();
        if let Some(revision) = revisions.skip_to_latest() {
            for tag in &revision.media.tags {
                apply_tag(&mut output, tag);
            }
            if let Some(track) = track_metadata(revision, track_id) {
                for tag in &track.tags {
                    apply_tag(&mut output, tag);
                }
            }
            // The current metadata revision and attachments stay in the
            // demuxer. Only packet-based pictures need a separate buffer.
            if let Some(visual) = cover_visual(revision, track_id) {
                describe_artwork(&mut output, &visual.data, visual.media_type.as_deref());
                return (output, artwork);
            }
        }
    }

    // MKV/WebM stores covers as Matroska attachments.
    if let Some(file) = pick_attachment_cover(format) {
        let media_type = file
            .media_type
            .as_deref()
            .filter(|value| value.trim().to_ascii_lowercase().starts_with("image/"));
        describe_artwork(&mut output, &file.data, media_type);
        return (output, artwork);
    }

    // An attached-picture video packet is consumed during extraction.
    if !cover_packet_candidate_ids(format, track_id).is_empty() {
        if let Some((data, mime)) = extract_cover_from_packets(format, track_id) {
            describe_artwork(&mut output, &data, Some(mime));
            artwork = data;
        }
        rewind_audio_track(format, track_id);
    }

    (output, artwork)
}

fn time_to_ms(time: Time) -> u64 {
    time.as_millis().max(0).min(i128::from(u64::MAX)) as u64
}

fn chapter_title_from_tags(tags: &[Tag]) -> String {
    for tag in tags {
        if let Some(StandardTag::ChapterTitle(value)) = tag.std.as_ref() {
            return repair_mislabeled_id3_text(value.trim()).into_owned();
        }
    }
    for tag in tags {
        let key = tag.raw.key.trim().to_ascii_lowercase();
        if key == "title" || key.ends_with("@title") || key.contains("title") {
            let value = tag.raw.value.to_string();
            if !value.trim().is_empty() {
                return repair_mislabeled_id3_text(value.trim()).into_owned();
            }
        }
    }
    String::new()
}

fn flatten_chapter_group(group: &ChapterGroup, out: &mut Vec<PlayerChapterData>) {
    for item in &group.items {
        match item {
            ChapterGroupItem::Chapter(chapter) => {
                out.push(PlayerChapterData {
                    start_ms: time_to_ms(chapter.start_time),
                    end_ms: chapter.end_time.map(time_to_ms).unwrap_or(0),
                    title: chapter_title_from_tags(&chapter.tags),
                });
            }
            ChapterGroupItem::Group(nested) => flatten_chapter_group(nested, out),
        }
    }
}

fn parse_timestamp_ms(token: &str) -> Option<u64> {
    let token = token.trim().trim_end_matches(['-', '–', '—']);
    let parts: Vec<&str> = token.split(':').collect();
    match parts.as_slice() {
        [minutes, seconds] => {
            let minutes: u64 = minutes.parse().ok()?;
            let seconds: u64 = seconds.parse().ok()?;
            if seconds >= 60 {
                return None;
            }
            minutes
                .checked_mul(60)?
                .checked_add(seconds)?
                .checked_mul(1000)
        }
        [hours, minutes, seconds] => {
            let hours: u64 = hours.parse().ok()?;
            let minutes: u64 = minutes.parse().ok()?;
            let seconds: u64 = seconds.parse().ok()?;
            if minutes >= 60 || seconds >= 60 {
                return None;
            }
            hours
                .checked_mul(60)?
                .checked_add(minutes)?
                .checked_mul(60)?
                .checked_add(seconds)?
                .checked_mul(1000)
        }
        _ => None,
    }
}

fn parse_timestamp_chapter_list(text: &str) -> Vec<PlayerChapterData> {
    let mut chapters = Vec::new();
    for raw_line in text.lines() {
        let line = raw_line.trim();
        if line.is_empty() {
            continue;
        }
        let mut parts = line.splitn(2, char::is_whitespace);
        let Some(time_token) = parts.next() else {
            continue;
        };
        let Some(title) = parts.next() else {
            continue;
        };
        let Some(start_ms) = parse_timestamp_ms(time_token) else {
            continue;
        };
        let title = title.trim();
        if title.is_empty() {
            continue;
        }
        chapters.push(PlayerChapterData {
            start_ms,
            end_ms: 0,
            title: title.to_owned(),
        });
    }
    chapters
}

fn chapters_from_description_tags(format: &mut dyn FormatReader) -> Vec<PlayerChapterData> {
    let mut revisions = format.metadata();
    let revision = if let Some(revision) = revisions.current() {
        revision
    } else if let Some(revision) = revisions.skip_to_latest() {
        revision
    } else {
        return Vec::new();
    };
    for tag in &revision.media.tags {
        let key = tag.raw.key.trim().to_ascii_lowercase();
        if !(key.contains("description") || key.contains("synopsis") || key == "comment") {
            continue;
        }
        let parsed = parse_timestamp_chapter_list(&tag.raw.value.to_string());
        if parsed.len() >= 2 {
            return parsed;
        }
    }
    Vec::new()
}

fn extract_chapters(format: &mut dyn FormatReader) -> Vec<PlayerChapterData> {
    let mut chapters = Vec::new();
    if let Some(group) = format.chapters() {
        flatten_chapter_group(group, &mut chapters);
    }
    if chapters.len() < 2 {
        let from_description = chapters_from_description_tags(format);
        if from_description.len() >= 2 {
            chapters = from_description;
        }
    }
    chapters.sort_by_key(|chapter| chapter.start_ms);
    chapters.dedup_by_key(|chapter| chapter.start_ms);
    chapters
}

fn is_extension(path: &str, expected: &str) -> bool {
    std::path::Path::new(path)
        .extension()
        .and_then(|x| x.to_str())
        .is_some_and(|ext| ext.eq_ignore_ascii_case(expected))
}

const MAX_TTA_SEEK_TABLE_BYTES: usize = 8 * 1024 * 1024;
const MAX_TTA_FRAME_BYTES: usize = 16 * 1024 * 1024;
static MPC_INIT: Once = Once::new();

fn skip_leading_id3v2(file: &mut File, file_len: u64) -> Result<u64, String> {
    let mut offset = 0u64;
    for _ in 0..8 {
        if offset.saturating_add(10) > file_len {
            break;
        }
        file.seek(SeekFrom::Start(offset))
            .map_err(|e| format!("tta seek id3: {e}"))?;
        let mut header = [0u8; 10];
        file.read_exact(&mut header)
            .map_err(|e| format!("tta read id3: {e}"))?;
        if &header[..3] != b"ID3" {
            return Ok(offset);
        }
        if header[6..10].iter().any(|&b| b >= 0x80) {
            return Err("invalid tta id3v2 size".to_owned());
        }
        let payload_len = (u64::from(header[6]) << 21)
            | (u64::from(header[7]) << 14)
            | (u64::from(header[8]) << 7)
            | u64::from(header[9]);
        let footer_len = if header[5] & 0x10 != 0 { 10u64 } else { 0u64 };
        let next = offset
            .checked_add(10)
            .and_then(|v| v.checked_add(payload_len))
            .and_then(|v| v.checked_add(footer_len))
            .ok_or_else(|| "tta id3v2 offset overflow".to_owned())?;
        if next > file_len {
            return Err("tta id3v2 extends past end of file".to_owned());
        }
        offset = next;
    }
    Ok(offset)
}

fn open_tta_path(path: &str) -> Result<player_handle, String> {
    let mut file = File::open(path).map_err(|e| format!("open tta: {e}"))?;
    let file_len = file
        .metadata()
        .map_err(|e| format!("tta metadata: {e}"))?
        .len();
    let audio_offset = skip_leading_id3v2(&mut file, file_len)?;
    if audio_offset.saturating_add(22) > file_len {
        return Err("tta header truncated".to_owned());
    }
    file.seek(SeekFrom::Start(audio_offset))
        .map_err(|e| format!("tta seek header: {e}"))?;
    let mut header_raw = [0u8; 22];
    file.read_exact(&mut header_raw)
        .map_err(|e| format!("tta read header: {e}"))?;
    if &header_raw[..4] != b"TTA1" {
        return Err("invalid tta magic".to_owned());
    }
    let sample_rate = u32::from_le_bytes([
        header_raw[10],
        header_raw[11],
        header_raw[12],
        header_raw[13],
    ]);
    let total_samples = u32::from_le_bytes([
        header_raw[14],
        header_raw[15],
        header_raw[16],
        header_raw[17],
    ]);
    let reg_samples = (u64::from(sample_rate) * 256) / 245;
    if reg_samples == 0 {
        return Err("unsupported tta sample rate".to_owned());
    }
    let num_frames = if total_samples == 0 {
        0u64
    } else {
        u64::from(total_samples).div_ceil(reg_samples)
    };
    let seek_table_bytes = usize::try_from(num_frames)
        .ok()
        .and_then(|n| n.checked_mul(4))
        .and_then(|n| n.checked_add(4))
        .ok_or_else(|| "tta seek table size overflow".to_owned())?;
    if seek_table_bytes > MAX_TTA_SEEK_TABLE_BYTES {
        return Err("invalid tta seek table size".to_owned());
    }
    let meta_len = 22usize
        .checked_add(seek_table_bytes)
        .ok_or_else(|| "tta header size overflow".to_owned())?;
    let frame_data_start = audio_offset
        .checked_add(meta_len as u64)
        .ok_or_else(|| "tta frame offset overflow".to_owned())?;
    if frame_data_start > file_len {
        return Err("tta seek table truncated".to_owned());
    }

    let mut meta_buf = vec![0u8; meta_len];
    file.seek(SeekFrom::Start(audio_offset))
        .map_err(|e| format!("tta seek meta: {e}"))?;
    file.read_exact(&mut meta_buf)
        .map_err(|e| format!("tta read meta: {e}"))?;
    let decoder = oxideav_tta::Decoder::new(&meta_buf).map_err(|e| format!("tta probe: {e}"))?;
    let sample_rate = decoder.header.sample_rate;
    let channels = decoder.header.channels;
    if sample_rate == 0 || channels == 0 || !(16..=24).contains(&decoder.header.bits_per_sample) {
        return Err("unsupported tta stream parameters".to_owned());
    }
    let duration_ms =
        ((u128::from(decoder.header.total_samples) * 1_000) / u128::from(sample_rate)) as u64;
    Ok(player_handle {
        state: DecoderState::Tta(TtaState {
            file,
            file_len,
            audio_offset,
            header: decoder.header,
            frames: decoder.frames,
            seek_table_crc_ok: decoder.seek_table_crc_ok,
            frame_buf: Vec::new(),
            info: player_info {
                sample_rate,
                channels,
                duration_ms,
            },
            metadata: player_metadata::default(),
            pending: Vec::new(),
            pending_offset: 0,
            position_frames: 0,
            current_frame: 0,
            seek_skip_frames: 0,
            eof: false,
        }),
    })
}

fn parse_fraction_u32(value: &str) -> (u32, u32) {
    let trimmed = value.trim();
    let mut parts = trimmed.splitn(2, '/');
    let first = parts
        .next()
        .and_then(|part| part.trim().parse::<u32>().ok())
        .unwrap_or(0);
    let second = parts
        .next()
        .and_then(|part| part.trim().parse::<u32>().ok())
        .unwrap_or(0);
    (first, second)
}

fn ape_metadata(tag: &ape_decoder::ApeTag) -> player_metadata {
    let mut metadata = player_metadata::default();
    if let Some(value) = tag.title() {
        copy_text(&mut metadata.title, value);
    }
    if let Some(value) = tag.artist() {
        copy_text(&mut metadata.artist, value);
    }
    if let Some(value) = tag.album() {
        copy_text(&mut metadata.album, value);
    }
    if let Some(value) = tag.genre() {
        copy_text(&mut metadata.genre, value);
    }
    if let Some(value) = tag.year() {
        metadata.year = value
            .trim()
            .chars()
            .take(4)
            .collect::<String>()
            .parse::<u16>()
            .unwrap_or(0);
    }
    if let Some(value) = tag.track() {
        let (number, total) = parse_fraction_u32(value);
        metadata.track_number = number;
        metadata.track_total = total;
    }
    if let Some(value) = tag.get("disc").or_else(|| tag.get("discnumber")) {
        let (number, total) = parse_fraction_u32(value);
        metadata.disc_number = number;
        metadata.disc_total = total;
    }
    metadata
}

fn open_ape_path(path: &str) -> Result<player_handle, String> {
    let file = File::open(path).map_err(|e| format!("open ape: {e}"))?;
    let mut decoder = ape_decoder::ApeDecoder::new(file).map_err(|e| format!("ape probe: {e}"))?;
    let ape_info = decoder.info().clone();
    if ape_info.sample_rate == 0 || ape_info.channels == 0 || ape_info.channels > 8 {
        return Err("unsupported ape stream parameters".to_owned());
    }
    if !matches!(ape_info.bits_per_sample, 8 | 16 | 24 | 32) {
        return Err("unsupported ape bit depth".to_owned());
    }
    let metadata = decoder
        .read_tag()
        .ok()
        .flatten()
        .map(|tag| ape_metadata(&tag))
        .unwrap_or_default();
    Ok(player_handle {
        state: DecoderState::Ape(Box::new(ApeState {
            decoder,
            info: player_info {
                sample_rate: ape_info.sample_rate,
                channels: ape_info.channels,
                duration_ms: ape_info.duration_ms,
            },
            metadata,
            pending: Vec::new(),
            pending_offset: 0,
            position_frames: 0,
            current_frame: 0,
            seek_skip_frames: 0,
            eof: false,
        })),
    })
}

fn open_wavpack_path(path: &str) -> Result<player_handle, String> {
    Ok(player_handle {
        state: DecoderState::WavPack(WavPackState::open(path)?),
    })
}

fn open_musepack_reader(path: &str) -> Result<(Box<MpcFileReader>, *mut CrystuneMpc), String> {
    MPC_INIT.call_once(|| unsafe { crystune_mpc_global_init() });
    let file = File::open(path).map_err(|e| format!("open musepack: {e}"))?;
    let file_len = file
        .metadata()
        .map_err(|e| format!("musepack metadata: {e}"))?
        .len();
    let len = i32::try_from(file_len)
        .map_err(|_| "musepack file exceeds 2 GiB stream limit".to_owned())?;
    let mut reader = Box::new(MpcFileReader {
        reader: BufReader::new(file),
        len,
    });
    let callbacks = CrystuneMpcCallbacks {
        read: mpc_cb_read,
        seek: mpc_cb_seek,
        tell: mpc_cb_tell,
        get_size: mpc_cb_get_size,
        ctx: (&mut *reader as *mut MpcFileReader).cast::<c_void>(),
    };
    let mut decoder = ptr::null_mut();
    let result = unsafe { crystune_mpc_open_callbacks(&callbacks, &mut decoder) };
    if result != 0 || decoder.is_null() {
        return Err(format!("musepack probe: {result}"));
    }
    Ok((reader, decoder))
}

fn open_musepack_path(path: &str) -> Result<player_handle, String> {
    let (reader, decoder) = open_musepack_reader(path)?;
    let sample_rate = unsafe { crystune_mpc_sample_rate(decoder) };
    let channels = unsafe { crystune_mpc_channels(decoder) };
    let total_samples = unsafe { crystune_mpc_total_samples(decoder) };
    if sample_rate == 0 || channels == 0 || channels > 2 {
        unsafe { crystune_mpc_close(decoder) };
        return Err("unsupported musepack stream parameters".to_owned());
    }
    let duration_ms = ((u128::from(total_samples) * 1_000) / u128::from(sample_rate)) as u64;
    Ok(player_handle {
        state: DecoderState::Musepack(MusepackState {
            path: path.to_owned(),
            _reader: reader,
            decoder,
            info: player_info {
                sample_rate,
                channels,
                duration_ms,
            },
            metadata: player_metadata::default(),
        }),
    })
}

fn reopen_musepack_decoder(state: &mut MusepackState) -> Result<(), String> {
    // Keep the original reader and decoder paired until the replacement has
    // passed validation. Dropping either state closes its own decoder first.
    let DecoderState::Musepack(reopened) = open_musepack_path(&state.path)?.state else {
        unreachable!();
    };
    if !state.info.same_output_format(&reopened.info) {
        return Err("musepack format changed during seek".to_owned());
    }
    *state = reopened;
    Ok(())
}

fn seek_musepack_by_decode(state: &mut MusepackState, target_frame: u64) -> Result<(), String> {
    reopen_musepack_decoder(state)?;
    let channels = usize::from(state.info.channels);
    let mut remaining = target_frame;
    let mut scratch = vec![0.0f32; 4096 * channels];
    while remaining > 0 {
        let request = remaining.min(4096) as u32;
        let read = unsafe { crystune_mpc_read_f32(state.decoder, scratch.as_mut_ptr(), request) };
        if read < 0 {
            return Err("musepack seek decode failed".to_owned());
        }
        if read == 0 {
            return Err("musepack ended before seek target".to_owned());
        }
        remaining = remaining.saturating_sub(read as u64);
    }
    Ok(())
}

fn open_path(path: &str) -> Result<player_handle, String> {
    if is_extension(path, "ape") {
        return open_ape_path(path);
    }
    if is_extension(path, "tta") {
        return open_tta_path(path);
    }
    if is_extension(path, "wv") {
        return open_wavpack_path(path);
    }
    if is_extension(path, "mpc") || is_extension(path, "mp+") || is_extension(path, "mpp") {
        return open_musepack_path(path);
    }
    let file = File::open(path).map_err(|e| format!("open: {e}"))?;
    let mss = MediaSourceStream::new(Box::new(file), Default::default());
    let mut hint = Hint::new();
    if let Some(ext) = std::path::Path::new(path)
        .extension()
        .and_then(|x| x.to_str())
    {
        hint.with_extension(ext);
    }
    let metadata_options = MetadataOptions::default()
        .limit_tag_bytes(Limit::Maximum(512 * 1024))
        .limit_visual_bytes(Limit::Maximum(MAX_ARTWORK_BYTES));
    let mut format = symphonia::default::get_probe()
        .probe(&hint, mss, Default::default(), metadata_options)
        .map_err(|e| format!("probe: {e}"))?;
    let media_duration_ms =
        duration_to_ms(format.media_info().time_base, format.media_info().duration);
    let track = format
        .default_track(TrackType::Audio)
        .ok_or_else(|| "no playable audio track".to_owned())?;
    let track_id = track.id;
    let time_base = track.time_base;
    let duration_ms = duration_to_ms(time_base, track.duration).max(media_duration_ms);
    let num_frames = track.num_frames;
    let params = track
        .codec_params
        .as_ref()
        .and_then(|params| params.audio())
        .ok_or_else(|| "missing audio codec parameters".to_owned())?
        .clone();
    // Registration is immutable after startup. Each track gets an independent
    // decoder, including when the next file is opened on a prefetch worker.
    static CODECS: LazyLock<CodecRegistry> = LazyLock::new(|| {
        let mut codecs = CodecRegistry::new();
        symphonia::default::register_enabled_codecs(&mut codecs);
        codecs.register_audio_decoder::<OpusDecoder>();
        codecs
    });
    let decoder = CODECS
        .make_audio_decoder(&params, &AudioDecoderOptions::default())
        .map_err(|e| format!("decoder: {e}"))?;
    let sample_rate = params
        .sample_rate
        .ok_or_else(|| "missing sample rate".to_owned())?;
    let channels = params
        .channels
        .ok_or_else(|| "missing channel count".to_owned())?
        .count();
    let channels = u16::try_from(channels).map_err(|_| "too many channels".to_owned())?;
    if sample_rate == 0 || channels == 0 {
        return Err("unsupported symphonia stream parameters".to_owned());
    }
    let presentation = if params.codec == CODEC_ID_AAC
        && format.format_info().format == FORMAT_ID_ISOMP4
        && track.delay.is_none()
        && track.padding.is_none()
        && time_base.is_some_and(|tb| tb.numer.get() == 1 && tb.denom.get() == sample_rate)
    {
        num_frames.and_then(|frames| {
            mp4_edit::for_track(path, format.as_mut(), track_id, sample_rate, frames)
        })
    } else {
        None
    };
    let (metadata, artwork) = extract_metadata(format.as_mut(), track_id);
    let chapters = extract_chapters(format.as_mut());
    let duration_ms = if let Some(edit) = presentation {
        (u128::from(edit.frames) * 1000 / u128::from(sample_rate)).min(u128::from(u64::MAX)) as u64
    } else if duration_ms == 0 {
        num_frames
            .map(|frames| ((u128::from(frames) * 1_000) / u128::from(sample_rate)) as u64)
            .unwrap_or(0)
    } else {
        duration_ms
    };
    Ok(player_handle {
        state: DecoderState::Symphonia(SymphoniaState {
            path: path.to_owned(),
            format: Mutex::new(format),
            decoder,
            track_id,
            info: player_info {
                sample_rate,
                channels,
                duration_ms,
            },
            metadata,
            packet_artwork: artwork,
            chapters,
            pending: 0..0,
            position_frames: 0,
            seek_skip_frames: presentation.map_or(0, |edit| edit.start),
            time_base,
            presentation,
            sequential_seek: matches!(params.codec, CODEC_ID_ADPCM_IMA_WAV | CODEC_ID_ADPCM_MS),
            eof: false,
        }),
    })
}

fn read_symphonia(state: &mut SymphoniaState, out: &mut [f32]) -> Result<usize, String> {
    let channels = usize::from(state.info.channels);
    while state.pending.is_empty() {
        if state.eof {
            return Ok(0);
        }
        if state
            .presentation
            .is_some_and(|edit| state.position_frames >= edit.frames)
        {
            state.eof = true;
            return Ok(0);
        }
        let format = state
            .format
            .get_mut()
            .map_err(|_| "unavailable format reader")?;
        let packet = match format.next_packet() {
            Ok(Some(packet)) => packet,
            Ok(None) => {
                state.eof = true;
                return Ok(0);
            }
            Err(Error::ResetRequired) => return Err("decoder reset required".to_owned()),
            Err(e) => return Err(format!("read packet: {e}")),
        };
        if packet.track_id != state.track_id {
            continue;
        }
        let decoded = state
            .decoder
            .decode(&packet)
            .map_err(|e| format!("decode: {e}"))?;
        if decoded.spec().rate() != state.info.sample_rate
            || decoded.spec().channels().count() != state.info.channels as usize
        {
            return Err("stream parameters changed mid-track".to_owned());
        }
        let frames = decoded.frames();
        let skip = state.seek_skip_frames.min(frames as u64) as usize;
        state.seek_skip_frames -= skip as u64;
        let count = if let Some(edit) = state.presentation {
            (edit.frames - state.position_frames).min((frames - skip) as u64) as usize
        } else {
            frames - skip
        };
        state.pending = skip..skip + count;
    }

    // The decoder owns its planar packet until the next decode or reset.
    // Interleave just the requested range directly into the caller's PCM
    // buffer, including reads smaller than a packet and partial final edits.
    let decoded = state.decoder.last_decoded();
    if decoded.num_planes() != channels || state.pending.end > decoded.frames() {
        return Err("invalid decoded frame range".to_owned());
    }
    let count = state.pending.len().min(out.len() / channels);
    let range = state.pending.start..state.pending.start + count;
    let dst = &mut out[..count * channels];
    use GenericAudioBufferRef::*;
    match decoded {
        U8(b) => b.slice(range).copy_to_slice_interleaved(dst),
        U16(b) => b.slice(range).copy_to_slice_interleaved(dst),
        U24(b) => b.slice(range).copy_to_slice_interleaved(dst),
        U32(b) => b.slice(range).copy_to_slice_interleaved(dst),
        S8(b) => b.slice(range).copy_to_slice_interleaved(dst),
        S16(b) => b.slice(range).copy_to_slice_interleaved(dst),
        S24(b) => b.slice(range).copy_to_slice_interleaved(dst),
        S32(b) => b.slice(range).copy_to_slice_interleaved(dst),
        F32(b) => b.slice(range).copy_to_slice_interleaved(dst),
        F64(b) => b.slice(range).copy_to_slice_interleaved(dst),
    }
    state.pending.start += count;
    state.position_frames = state.position_frames.saturating_add(count as u64);
    Ok(count)
}

fn fill_tta_pending(state: &mut TtaState) -> Result<bool, String> {
    while state.pending_offset >= state.pending.len() && !state.eof {
        state.pending.clear();
        state.pending_offset = 0;
        let Some(desc) = state.frames.get(state.current_frame) else {
            state.eof = true;
            return Ok(false);
        };
        let bits_per_sample = state.header.bits_per_sample;
        let channels = usize::from(state.info.channels);
        if channels == 0 || !(16..=24).contains(&bits_per_sample) {
            return Err("unsupported tta stream parameters".to_owned());
        }
        let disk_size =
            usize::try_from(desc.disk_size).map_err(|_| "tta frame too large".to_owned())?;
        if disk_size > MAX_TTA_FRAME_BYTES {
            return Err("tta frame exceeds safety limit".to_owned());
        }
        let abs_offset = state
            .audio_offset
            .checked_add(desc.file_offset)
            .ok_or_else(|| "tta frame offset overflow".to_owned())?;
        let frame_end = abs_offset
            .checked_add(u64::from(desc.disk_size))
            .ok_or_else(|| "tta frame offset overflow".to_owned())?;
        if frame_end > state.file_len {
            return Err("tta frame truncated".to_owned());
        }
        state.frame_buf.resize(disk_size, 0);
        state
            .file
            .seek(SeekFrom::Start(abs_offset))
            .map_err(|e| format!("tta seek io: {e}"))?;
        state
            .file
            .read_exact(&mut state.frame_buf)
            .map_err(|e| format!("tta read io: {e}"))?;
        let pcm = oxideav_tta::decode_frame(&state.header, desc, &state.frame_buf)
            .map_err(|e| format!("tta decode: {e}"))?;
        state.current_frame += 1;
        if pcm.is_empty() {
            continue;
        }
        let scale = (1i64 << (bits_per_sample - 1)) as f32;
        state.pending.reserve(pcm.len());
        for sample in pcm {
            state.pending.push((sample as f32 / scale).clamp(-1.0, 1.0));
        }
        if state.seek_skip_frames > 0 {
            let frames = state.pending.len() / channels;
            let skip = state.seek_skip_frames.min(frames as u64) as usize;
            state.pending_offset = skip * channels;
            state.seek_skip_frames -= skip as u64;
        }
    }
    Ok(state.pending_offset < state.pending.len())
}

fn pcm_bytes_to_f32(
    pcm: &[u8],
    channels: u16,
    bits_per_sample: u16,
    big_endian: bool,
    signed_8bit: bool,
    floating_point: bool,
    output: &mut Vec<f32>,
) -> Result<(), String> {
    let bytes_per_sample = usize::from(bits_per_sample / 8);
    let channels = usize::from(channels);
    if channels == 0 || bytes_per_sample == 0 {
        return Err("unsupported pcm layout".to_owned());
    }
    let frame_align = bytes_per_sample
        .checked_mul(channels)
        .ok_or_else(|| "pcm frame alignment overflow".to_owned())?;
    if frame_align == 0 || !pcm.len().is_multiple_of(frame_align) {
        return Err("unaligned pcm frame".to_owned());
    }
    output.clear();
    output.reserve(pcm.len() / bytes_per_sample);
    for sample in pcm.chunks_exact(bytes_per_sample) {
        let value = if floating_point && bits_per_sample == 32 {
            let bits = if big_endian {
                u32::from_be_bytes([sample[0], sample[1], sample[2], sample[3]])
            } else {
                u32::from_le_bytes([sample[0], sample[1], sample[2], sample[3]])
            };
            f32::from_bits(bits)
        } else {
            match bits_per_sample {
                8 => {
                    let value = sample[0] as i16;
                    let signed = if signed_8bit { value } else { value - 128 };
                    signed as f32 / 128.0
                }
                16 => {
                    let value = if big_endian {
                        i16::from_be_bytes([sample[0], sample[1]])
                    } else {
                        i16::from_le_bytes([sample[0], sample[1]])
                    };
                    value as f32 / 32_768.0
                }
                24 => {
                    let raw = if big_endian {
                        i32::from_be_bytes([
                            if sample[0] & 0x80 != 0 { 0xff } else { 0x00 },
                            sample[0],
                            sample[1],
                            sample[2],
                        ])
                    } else {
                        i32::from_le_bytes([
                            sample[0],
                            sample[1],
                            sample[2],
                            if sample[2] & 0x80 != 0 { 0xff } else { 0x00 },
                        ])
                    };
                    raw as f32 / 8_388_608.0
                }
                32 => {
                    let value = if big_endian {
                        i32::from_be_bytes([sample[0], sample[1], sample[2], sample[3]])
                    } else {
                        i32::from_le_bytes([sample[0], sample[1], sample[2], sample[3]])
                    };
                    value as f32 / 2_147_483_648.0
                }
                _ => return Err("unsupported pcm bit depth".to_owned()),
            }
        };
        output.push(if value.is_finite() {
            value.clamp(-1.0, 1.0)
        } else {
            0.0
        });
    }
    Ok(())
}

fn fill_ape_pending(state: &mut ApeState) -> Result<bool, String> {
    while state.pending_offset >= state.pending.len() && !state.eof {
        state.pending.clear();
        state.pending_offset = 0;
        if state.current_frame >= state.decoder.total_frames() {
            state.eof = true;
            return Ok(false);
        }
        let frame = state.current_frame;
        let pcm = state
            .decoder
            .decode_frame(frame)
            .map_err(|e| format!("ape decode: {e}"))?;
        state.current_frame = state.current_frame.saturating_add(1);
        let ape_info = state.decoder.info();
        pcm_bytes_to_f32(
            &pcm,
            ape_info.channels,
            ape_info.bits_per_sample,
            ape_info.is_big_endian,
            ape_info.is_signed_8bit,
            ape_info.is_floating_point,
            &mut state.pending,
        )?;
        if state.seek_skip_frames > 0 {
            let channels = usize::from(state.info.channels);
            let frames = state.pending.len() / channels;
            let skip = state.seek_skip_frames.min(frames as u64) as usize;
            state.pending_offset = skip * channels;
            state.seek_skip_frames -= skip as u64;
        }
    }
    Ok(state.pending_offset < state.pending.len())
}

#[no_mangle]
/// # Safety
///
/// `path_utf8` must point to a valid NUL-terminated UTF-8 string and `out` must be writable.
/// A successful call transfers ownership of the returned handle to the caller.
pub unsafe extern "C" fn player_core_open(
    path_utf8: *const c_char,
    out: *mut *mut player_handle,
) -> i32 {
    if path_utf8.is_null() || out.is_null() {
        return -1;
    }
    match open_inner(CStr::from_ptr(path_utf8)) {
        Ok(handle) => {
            *out = Box::into_raw(Box::new(handle));
            0
        }
        Err(_) => {
            *out = ptr::null_mut();
            -2
        }
    }
}

#[no_mangle]
/// # Safety
///
/// `handle` must be a live handle returned by `player_core_open`, and `out` must be writable.
pub unsafe extern "C" fn player_core_info(
    handle: *const player_handle,
    out: *mut player_info,
) -> i32 {
    if handle.is_null() || out.is_null() {
        return -1;
    }
    *out = match &(*handle).state {
        DecoderState::Symphonia(state) => state.info,
        DecoderState::Tta(state) => state.info,
        DecoderState::WavPack(state) => state.info,
        DecoderState::Musepack(state) => state.info,
        DecoderState::Ape(state) => state.info,
    };
    0
}

#[no_mangle]
/// # Safety
///
/// `handle` must be a live handle returned by `player_core_open`, and `out` must be writable.
pub unsafe extern "C" fn player_core_metadata(
    handle: *const player_handle,
    out: *mut player_metadata,
) -> i32 {
    if handle.is_null() || out.is_null() {
        return -1;
    }
    *out = match &(*handle).state {
        DecoderState::Symphonia(state) => state.metadata,
        DecoderState::Tta(state) => state.metadata,
        DecoderState::WavPack(state) => state.metadata,
        DecoderState::Musepack(state) => state.metadata,
        DecoderState::Ape(state) => state.metadata,
    };
    0
}

#[no_mangle]
/// # Safety
///
/// `handle` must be live. When `out` is non-null, it must reference at least `capacity`
/// writable bytes.
pub unsafe extern "C" fn player_core_artwork_copy(
    handle: *const player_handle,
    out: *mut u8,
    capacity: u64,
) -> i64 {
    if handle.is_null() {
        return -1;
    }
    let DecoderState::Symphonia(state) = &(*handle).state else {
        return 0;
    };
    let size = state.metadata.artwork_size;
    if size == 0 {
        return 0;
    }
    if out.is_null() || capacity < size {
        return -2;
    }
    let copy = |bytes: &[u8]| {
        // Report only the picture advertised by this handle. Never write
        // through a stale capacity after reading new stream metadata.
        if bytes.len() as u64 != size {
            return -2;
        }
        ptr::copy_nonoverlapping(bytes.as_ptr(), out, bytes.len());
        size as i64
    };
    if !state.packet_artwork.is_empty() {
        return copy(&state.packet_artwork);
    }
    let Ok(mut format) = state.format.lock() else {
        return -1;
    };
    // current() preserves the revision chosen at open, even if later
    // packets have appended metadata to the log.
    if let Some(visual) = format
        .metadata()
        .current()
        .and_then(|rev| cover_visual(rev, state.track_id))
    {
        return copy(&visual.data);
    }
    pick_attachment_cover(format.as_ref()).map_or(0, |file| copy(&file.data))
}

fn chapters_for_handle(handle: &player_handle) -> &[PlayerChapterData] {
    match &handle.state {
        DecoderState::Symphonia(state) => &state.chapters,
        _ => &[],
    }
}

#[no_mangle]
/// # Safety
///
/// `handle` must be null or a live handle returned by `player_core_open`.
pub unsafe extern "C" fn player_core_chapter_count(handle: *const player_handle) -> i32 {
    if handle.is_null() {
        return -1;
    }
    chapters_for_handle(&*handle).len().min(i32::MAX as usize) as i32
}

#[no_mangle]
/// # Safety
///
/// `handle` must be a live handle. `out` must be valid for `capacity` elements when non-null.
pub unsafe extern "C" fn player_core_chapters_copy(
    handle: *const player_handle,
    out: *mut player_chapter,
    capacity: u32,
) -> i32 {
    if handle.is_null() {
        return -1;
    }
    let chapters = chapters_for_handle(&*handle);
    if chapters.is_empty() {
        return 0;
    }
    if capacity < chapters.len() as u32 {
        return -2;
    }
    if out.is_null() {
        return -1;
    }
    for (index, chapter) in chapters.iter().enumerate() {
        let slot = &mut *out.add(index);
        *slot = player_chapter {
            start_ms: chapter.start_ms,
            end_ms: chapter.end_ms,
            title: [0; PLAYER_CHAPTER_TITLE_CAPACITY],
        };
        copy_text(&mut slot.title, &chapter.title);
    }
    chapters.len().min(i32::MAX as usize) as i32
}

#[no_mangle]
/// # Safety
///
/// `handle` must be live and exclusively accessed for this call. `out` must reference enough
/// writable `f32` values for `max_frames` frames using the channel count reported by the handle.
pub unsafe extern "C" fn player_core_read_f32(
    handle: *mut player_handle,
    out: *mut f32,
    max_frames: u32,
) -> i32 {
    if handle.is_null() || out.is_null() || max_frames == 0 {
        return -1;
    }
    let state = &mut (*handle).state;
    let channels = match state {
        DecoderState::Symphonia(state) => state.info.channels as usize,
        DecoderState::Tta(state) => state.info.channels as usize,
        DecoderState::WavPack(state) => state.info.channels as usize,
        DecoderState::Musepack(state) => state.info.channels as usize,
        DecoderState::Ape(state) => state.info.channels as usize,
    };
    if channels == 0 {
        return -1;
    }
    let Some(sample_count) = (max_frames as usize).checked_mul(channels) else {
        return -1;
    };
    if sample_count > isize::MAX as usize / std::mem::size_of::<f32>() {
        return -1;
    }
    if let DecoderState::Symphonia(state) = state {
        return read_symphonia(state, std::slice::from_raw_parts_mut(out, sample_count))
            .map(|frames| frames as i32)
            .unwrap_or(-2);
    }
    if let DecoderState::WavPack(state) = state {
        return state
            .read(std::slice::from_raw_parts_mut(out, sample_count))
            .map(|frames| frames as i32)
            .unwrap_or(-2);
    }
    if let DecoderState::Musepack(state) = state {
        if state.decoder.is_null() {
            return -2;
        }
        return unsafe { crystune_mpc_read_f32(state.decoder, out, max_frames) };
    }
    let (pending, pending_offset, position_frames) = match state {
        DecoderState::Symphonia(_) => unreachable!(),
        DecoderState::Tta(state) => {
            if fill_tta_pending(state).is_err() {
                return -2;
            }
            (
                &state.pending,
                &mut state.pending_offset,
                &mut state.position_frames,
            )
        }
        DecoderState::Ape(state) => {
            if fill_ape_pending(state).is_err() {
                return -2;
            }
            (
                &state.pending,
                &mut state.pending_offset,
                &mut state.position_frames,
            )
        }
        DecoderState::Musepack(_) => unreachable!(),
        DecoderState::WavPack(_) => unreachable!(),
    };
    let available_frames = (pending.len() - *pending_offset) / channels;
    let frames = available_frames.min(max_frames as usize);
    let sample_count = frames * channels;
    ptr::copy_nonoverlapping(pending.as_ptr().add(*pending_offset), out, sample_count);
    *pending_offset += sample_count;
    *position_frames = (*position_frames).saturating_add(frames as u64);
    frames as i32
}

#[no_mangle]
/// # Safety
///
/// `handle` must be a live handle returned by `player_core_open`, and `out_position_ms` must be
/// writable.
pub unsafe extern "C" fn player_core_position_ms(
    handle: *const player_handle,
    out_position_ms: *mut u64,
) -> i32 {
    if handle.is_null() || out_position_ms.is_null() {
        return -1;
    }
    let (sample_rate, duration_ms, position_frames) = match &(*handle).state {
        DecoderState::Symphonia(state) => (
            state.info.sample_rate,
            state.info.duration_ms,
            state.position_frames,
        ),
        DecoderState::Tta(state) => (
            state.info.sample_rate,
            state.info.duration_ms,
            state.position_frames,
        ),
        DecoderState::WavPack(state) => (
            state.info.sample_rate,
            state.info.duration_ms,
            state.position_frames,
        ),
        DecoderState::Musepack(state) => (
            state.info.sample_rate,
            state.info.duration_ms,
            if state.decoder.is_null() {
                0
            } else {
                unsafe { crystune_mpc_position(state.decoder) }
            },
        ),
        DecoderState::Ape(state) => (
            state.info.sample_rate,
            state.info.duration_ms,
            state.position_frames,
        ),
    };
    if sample_rate == 0 {
        return -2;
    }
    let millis = (u128::from(position_frames) * 1_000) / u128::from(sample_rate);
    *out_position_ms = if duration_ms > 0 {
        (millis as u64).min(duration_ms)
    } else {
        millis as u64
    };
    0
}

#[no_mangle]
/// # Safety
///
/// `handle` must be a live handle returned by `player_core_open` and exclusively accessed for
/// this call.
pub unsafe extern "C" fn player_core_seek_ms(handle: *mut player_handle, position_ms: u64) -> i32 {
    if handle.is_null() {
        return -1;
    }
    let state = &mut (*handle).state;
    match state {
        DecoderState::Symphonia(state) => {
            if state.eof || state.sequential_seek {
                let Ok(player_handle {
                    state: DecoderState::Symphonia(reopened),
                }) = open_path(&state.path)
                else {
                    return -2;
                };
                if !state.info.same_output_format(&reopened.info) {
                    return -2;
                }
                *state = reopened;
            }
            let duration_ms = state.info.duration_ms;
            let target_ms = if duration_ms > 0 {
                position_ms.min(duration_ms)
            } else {
                position_ms
            };
            let at_end = duration_ms > 0 && target_ms >= duration_ms;
            // Demuxers often reject seeks at/ past the true EOF; land just before the end.
            let seek_ms = if at_end {
                duration_ms.saturating_sub(1)
            } else {
                target_ms
            };
            if state.sequential_seek {
                state.seek_skip_frames =
                    ((u128::from(seek_ms) * u128::from(state.info.sample_rate)) / 1_000)
                        .min(u128::from(u64::MAX)) as u64;
                state.position_frames = state.seek_skip_frames;
                state.eof = at_end;
                return 0;
            }
            // AAC overlap-add requires the previous access unit even for
            // seeks exactly on packet boundaries. Discard preroll plus the
            // intra-packet offset in frames, never in rounded milliseconds.
            let target_frame = (u128::from(seek_ms) * u128::from(state.info.sample_rate) / 1000)
                .min(u128::from(u64::MAX)) as u64;
            let media_frame = state
                .presentation
                .map(|edit| edit.start + target_frame.min(edit.frames));
            if let Some(edit) = state.presentation.filter(|_| at_end) {
                state.pending = 0..0;
                state.eof = true;
                state.position_frames = edit.frames;
                return 0;
            }
            let to = match media_frame {
                Some(frame) => SeekTo::Timestamp {
                    ts: Timestamp::new(frame.saturating_sub(1024) as i64),
                    track_id: state.track_id,
                },
                None => SeekTo::Time {
                    time: Time::from_millis_u64(seek_ms),
                    track_id: Some(state.track_id),
                },
            };
            let Ok(format) = state.format.get_mut() else {
                return -2;
            };
            let seeked = match format.seek(SeekMode::Accurate, to) {
                Ok(seeked) => seeked,
                Err(_) if duration_ms > 0 && seek_ms.saturating_add(500) >= duration_ms => {
                    state.pending = 0..0;
                    state.eof = true;
                    state.seek_skip_frames = 0;
                    state.position_frames =
                        ((u128::from(duration_ms) * u128::from(state.info.sample_rate)) / 1_000)
                            .min(u128::from(u64::MAX)) as u64;
                    return 0;
                }
                Err(_) => return -2,
            };

            state.decoder.reset();
            state.pending = 0..0;
            state.eof = at_end;
            state.seek_skip_frames = if let Some(frame) = media_frame {
                frame.saturating_sub(seeked.actual_ts.get().max(0) as u64)
            } else {
                state.time_base.map_or(0, |base| {
                    let delta = seeked.required_ts.saturating_delta(seeked.actual_ts).get();
                    let ticks = u128::from(delta.max(0) as u64);
                    let frames = ticks
                        .saturating_mul(u128::from(base.numer.get()))
                        .saturating_mul(u128::from(state.info.sample_rate))
                        / u128::from(base.denom.get());
                    frames.min(u128::from(u64::MAX)) as u64
                })
            };
            state.position_frames = if at_end {
                ((u128::from(duration_ms) * u128::from(state.info.sample_rate)) / 1_000)
                    .min(u128::from(u64::MAX)) as u64
            } else {
                target_frame
            };
            0
        }
        DecoderState::Tta(state) => {
            let sample_rate = state.info.sample_rate;
            if sample_rate == 0 {
                return -2;
            }
            let target_ms = if state.info.duration_ms > 0 {
                position_ms.min(state.info.duration_ms)
            } else {
                position_ms
            };
            let target_sample = ((u128::from(target_ms) * u128::from(sample_rate)) / 1_000)
                .min(u128::from(u64::MAX)) as u64;
            let total_samples = u64::from(state.header.total_samples);
            if target_sample >= total_samples {
                state.pending.clear();
                state.pending_offset = 0;
                state.current_frame = state.frames.len();
                state.seek_skip_frames = 0;
                state.position_frames = total_samples;
                state.eof = true;
                return 0;
            }
            if !state.seek_table_crc_ok {
                return -2;
            }
            let regular_samples = u64::from(state.header.regular_frame_samples());
            if regular_samples == 0 {
                return -2;
            }
            let Ok(frame_index) = usize::try_from(target_sample / regular_samples) else {
                return -2;
            };
            let sample_offset = target_sample % regular_samples;
            let Some(frame) = state.frames.get(frame_index) else {
                return -2;
            };
            if sample_offset >= u64::from(frame.sample_count) {
                return -2;
            }
            state.pending.clear();
            state.pending_offset = 0;
            state.current_frame = frame_index;
            state.seek_skip_frames = sample_offset;
            state.position_frames = target_sample;
            state.eof = false;
            0
        }
        DecoderState::WavPack(state) => state.seek(position_ms).map(|_| 0).unwrap_or(-2),
        DecoderState::Musepack(state) => {
            let sample_rate = state.info.sample_rate;
            if sample_rate == 0 || state.decoder.is_null() {
                return -2;
            }
            let target_ms = if state.info.duration_ms > 0 {
                position_ms.min(state.info.duration_ms)
            } else {
                position_ms
            };
            let total = unsafe { crystune_mpc_total_samples(state.decoder) };
            let target_frame = ((u128::from(target_ms) * u128::from(sample_rate)) / 1_000)
                .min(u128::from(total)) as u64;
            if unsafe { crystune_mpc_seek(state.decoder, target_frame) } == 0 {
                0
            } else {
                seek_musepack_by_decode(state, target_frame).map_or(-2, |_| 0)
            }
        }
        DecoderState::Ape(state) => {
            let sample_rate = state.info.sample_rate;
            if sample_rate == 0 {
                return -2;
            }
            let target_ms = if state.info.duration_ms > 0 {
                position_ms.min(state.info.duration_ms)
            } else {
                position_ms
            };
            let target_sample = ((u128::from(target_ms) * u128::from(sample_rate)) / 1_000)
                .min(u128::from(state.decoder.info().total_samples))
                as u64;
            if target_sample >= state.decoder.info().total_samples {
                state.pending.clear();
                state.pending_offset = 0;
                state.current_frame = state.decoder.total_frames();
                state.seek_skip_frames = 0;
                state.position_frames = state.decoder.info().total_samples;
                state.eof = true;
                return 0;
            }
            let seeked = match state.decoder.seek(target_sample) {
                Ok(seeked) => seeked,
                Err(_) => return -2,
            };
            state.pending.clear();
            state.pending_offset = 0;
            state.current_frame = seeked.frame_index;
            state.seek_skip_frames = u64::from(seeked.skip_samples);
            state.position_frames = target_sample;
            state.eof = false;
            0
        }
    }
}

#[no_mangle]
/// # Safety
///
/// `handle` must be null or a live handle returned by `player_core_open`. A non-null handle must
/// be passed exactly once and must not be used after this call.
pub unsafe extern "C" fn player_core_close(handle: *mut player_handle) {
    if !handle.is_null() {
        drop(Box::from_raw(handle));
    }
}

#[cfg(test)]
mod musepack_tests;

#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        ffi::CString,
        fs,
        process::Command,
        time::{SystemTime, UNIX_EPOCH},
    };

    fn tiny_stereo_wav(frames: usize) -> Vec<u8> {
        let channels = 2u16;
        let sample_rate = 44_100u32;
        let bits_per_sample = 16u16;
        let block_align = channels * (bits_per_sample / 8);
        let data_len = frames * block_align as usize;
        let mut wav = Vec::with_capacity(44 + data_len);
        wav.extend_from_slice(b"RIFF");
        wav.extend_from_slice(&(36u32 + data_len as u32).to_le_bytes());
        wav.extend_from_slice(b"WAVEfmt ");
        wav.extend_from_slice(&16u32.to_le_bytes());
        wav.extend_from_slice(&1u16.to_le_bytes());
        wav.extend_from_slice(&channels.to_le_bytes());
        wav.extend_from_slice(&sample_rate.to_le_bytes());
        wav.extend_from_slice(&(sample_rate * block_align as u32).to_le_bytes());
        wav.extend_from_slice(&block_align.to_le_bytes());
        wav.extend_from_slice(&bits_per_sample.to_le_bytes());
        wav.extend_from_slice(b"data");
        wav.extend_from_slice(&(data_len as u32).to_le_bytes());
        for frame in 0..frames {
            let sample = ((frame as i32 * 257) % 32_000) as i16;
            wav.extend_from_slice(&sample.to_le_bytes());
            wav.extend_from_slice(&(-sample).to_le_bytes());
        }
        wav
    }

    fn c_text<const N: usize>(value: &[c_char; N]) -> String {
        let len = value.iter().position(|byte| *byte == 0).unwrap_or(N);
        let bytes: Vec<u8> = value[..len].iter().map(|byte| *byte as u8).collect();
        String::from_utf8(bytes).unwrap()
    }

    #[test]
    fn repairs_gbk_bytes_mislabeled_as_latin1() {
        let gbk_title = [0xd6, 0xd0, 0xce, 0xc4, 0xd2, 0xf4, 0xc0, 0xd6];
        let mojibake: String = gbk_title.iter().map(|&b| char::from(b)).collect();
        assert_eq!(repair_mislabeled_id3_text(&mojibake).as_ref(), "中文音乐");
        assert_eq!(repair_mislabeled_id3_text("café").as_ref(), "café");
        assert_eq!(
            repair_mislabeled_id3_text("正确的UTF-8标题").as_ref(),
            "正确的UTF-8标题"
        );
    }

    #[test]
    fn pcm_mixed_read_sizes_preserve_samples_and_output_bounds() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-blocks-{nonce}.wav"));
        let wav = tiny_stereo_wav(49_123);
        fs::write(&path, &wav).unwrap();
        let mut h = open_path(path.to_str().unwrap()).unwrap();
        let mut out = vec![0f32; 8192 * 2 + 1];
        let mut pos = 44;
        for want in [16, 8192, 1, 123, 4096].into_iter().cycle() {
            out.fill(f32::NAN);
            let frames = unsafe { player_core_read_f32(&mut h, out.as_mut_ptr(), want) };
            assert!((0..=want as i32).contains(&frames));
            let count = 2 * frames as usize;
            assert!(out[count..].iter().all(|v| v.is_nan()));
            if frames == 0 {
                break;
            }
            for &value in &out[..count] {
                let sample = i16::from_le_bytes([wav[pos], wav[pos + 1]]);
                assert_eq!(value, f32::from(sample) / 32768.0);
                pos += 2;
            }
        }
        assert_eq!(pos, wav.len());
        drop(h);
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn c_api_decodes_pcm_wav_to_f32() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-{nonce}.wav"));
        fs::write(&path, tiny_stereo_wav(128)).unwrap();
        let c_path = CString::new(path.to_string_lossy().as_bytes()).unwrap();
        let mut handle = ptr::null_mut();

        unsafe {
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            assert!(!handle.is_null());
            let mut info = player_info {
                sample_rate: 0,
                channels: 0,
                duration_ms: 0,
            };
            assert_eq!(player_core_info(handle, &mut info), 0);
            assert_eq!(info.sample_rate, 44_100);
            assert_eq!(info.channels, 2);
            assert_eq!(info.duration_ms, 2);

            let mut output = vec![0.0f32; 2 * 64];
            let mut total = 0;
            loop {
                let read = player_core_read_f32(handle, output.as_mut_ptr(), 64);
                assert!(read >= 0);
                if read == 0 {
                    break;
                }
                assert!(output[..read as usize * 2]
                    .iter()
                    .all(|sample| sample.is_finite()));
                total += read;
            }
            assert_eq!(total, 128);
            player_core_close(handle);
        }
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn c_api_reports_position_and_seeks_wav() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-seek-{nonce}.wav"));
        fs::write(&path, tiny_stereo_wav(44_100)).unwrap();
        let c_path = CString::new(path.to_string_lossy().as_bytes()).unwrap();
        let mut handle = ptr::null_mut();

        unsafe {
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            let mut info = player_info {
                sample_rate: 0,
                channels: 0,
                duration_ms: 0,
            };
            assert_eq!(player_core_info(handle, &mut info), 0);
            assert_eq!(info.duration_ms, 1_000);

            let mut output = [0.0f32; 200];
            assert_eq!(player_core_read_f32(handle, output.as_mut_ptr(), 100), 100);
            let mut position = 0;
            assert_eq!(player_core_position_ms(handle, &mut position), 0);
            assert_eq!(position, 2);

            assert_eq!(player_core_seek_ms(handle, 500), 0);
            assert_eq!(player_core_position_ms(handle, &mut position), 0);
            assert_eq!(position, 500);
            assert_eq!(player_core_read_f32(handle, output.as_mut_ptr(), 1), 1);
            let expected = (((22_050i32 * 257) % 32_000) as i16) as f32 / 32_768.0;
            assert!((output[0] - expected).abs() < 0.000_1);
            assert!((output[1] + expected).abs() < 0.000_1);

            assert_eq!(player_core_seek_ms(handle, 1_000), 0);
            assert_eq!(player_core_read_f32(handle, output.as_mut_ptr(), 1), 0);
            player_core_close(handle);
        }
        fs::remove_file(path).unwrap();
    }

    #[test]
    #[ignore = "requires ffmpeg to generate an AAC edit list"]
    fn ffmpeg_aac_edit_list_matches_pcm_and_seek_positions() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!("crystune-edits-{nonce}"));
        fs::create_dir_all(&dir).unwrap();
        let wav = dir.join("test.wav");
        let mp4 = dir.join("test.m4a");
        fs::write(&wav, tiny_stereo_wav(44_100)).unwrap();
        assert!(Command::new("ffmpeg")
            .args(["-v", "error", "-i"])
            .arg(&wav)
            // PNS synthesizes noise from decoder history. Disable it for a
            // sample-by-sample comparison after random access.
            .args([
                "-c:a",
                "aac",
                "-aac_pns",
                "0",
                "-use_editlist",
                "1",
                "-movflags",
                "+faststart"
            ])
            .arg(&mp4)
            .status()
            .unwrap()
            .success());
        let reference = Command::new("ffmpeg")
            .args(["-v", "error", "-i"])
            .arg(&mp4)
            .args(["-f", "f32le", "-"])
            .output()
            .unwrap();
        assert!(reference.status.success());
        // A padded final packet is fine, but every f32le sample must be complete.
        let (samples, remainder) = reference.stdout.as_chunks::<4>();
        assert!(remainder.is_empty(), "truncated FFmpeg reference sample");
        let expected: Vec<_> = samples
            .iter()
            .take(88_200)
            .copied()
            .map(f32::from_le_bytes)
            .collect();
        assert_eq!(expected.len(), 88_200);
        let mut h = open_path(mp4.to_str().unwrap()).unwrap();
        let mut info = player_info {
            sample_rate: 0,
            channels: 0,
            duration_ms: 0,
        };
        unsafe {
            assert_eq!(player_core_info(&h, &mut info), 0);
        }
        assert_eq!(
            (info.sample_rate, info.channels, info.duration_ms),
            (44_100, 2, 1000)
        );
        let mut block = [0.0; 514];
        for (i, ms) in [0, 500, 0, 999, 1000].into_iter().enumerate() {
            if i > 0 {
                unsafe {
                    assert_eq!(player_core_seek_ms(&mut h, ms), 0);
                }
            }
            let start = (ms as usize * 44_100 / 1000) * 2;
            let mut actual = Vec::new();
            loop {
                let n = unsafe { player_core_read_f32(&mut h, block.as_mut_ptr(), 257) };
                assert!((0..=257).contains(&n));
                if n == 0 {
                    break;
                }
                actual.extend_from_slice(&block[..2 * n as usize]);
                assert!(actual.len() <= expected.len());
            }
            assert_eq!(actual.len(), expected.len() - start, "at {ms} ms");
            for (&v, &r) in actual.iter().zip(&expected[start..]) {
                assert!(
                    (v - r).abs() < 0.001,
                    "sample mismatch at {ms} ms: {v} vs {r}"
                );
            }
            let mut position = 0;
            unsafe {
                assert_eq!(player_core_position_ms(&h, &mut position), 0);
            }
            assert_eq!(position, 1000);
        }
        drop(h);
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    #[ignore = "requires ffmpeg and exercises the release format matrix"]
    fn ffmpeg_reference_format_matrix_decodes_cleanly() {
        if Command::new("ffmpeg").arg("-version").output().is_err() {
            eprintln!("ffmpeg unavailable; skipping reference format matrix");
            return;
        }
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let directory = std::env::temp_dir().join(format!("crystune-formats-{nonce}"));
        fs::create_dir_all(&directory).unwrap();
        let source = directory.join("source.wav");
        fs::write(&source, tiny_stereo_wav(44_100)).unwrap();
        let formats: &[(&str, &[&str])] = &[
            ("reference.mp3", &["-c:a", "libmp3lame", "-b:a", "128k"]),
            ("reference.mp2", &["-c:a", "mp2", "-b:a", "192k"]),
            ("reference.flac", &["-c:a", "flac"]),
            ("reference.ogg", &["-c:a", "libvorbis", "-q:a", "5"]),
            ("reference.opus", &["-c:a", "libopus", "-b:a", "96k"]),
            ("reference.aac", &["-c:a", "aac", "-f", "adts"]),
            ("reference-aac.m4a", &["-c:a", "aac", "-b:a", "128k"]),
            ("reference-alac.m4a", &["-c:a", "alac"]),
            ("reference.aiff", &["-c:a", "pcm_s16be"]),
            ("reference-adpcm.wav", &["-c:a", "adpcm_ima_wav"]),
            ("reference.mka", &["-c:a", "libvorbis"]),
            ("reference.caf", &["-c:a", "alac"]),
            ("reference.tta", &["-c:a", "tta"]),
            ("reference.wv", &["-c:a", "wavpack"]),
        ];

        for (name, options) in formats {
            let output = directory.join(name);
            let status = Command::new("ffmpeg")
                .args(["-hide_banner", "-loglevel", "error", "-y", "-i"])
                .arg(&source)
                .args(*options)
                .arg(&output)
                .status()
                .unwrap();
            assert!(status.success(), "ffmpeg failed to create {name}");

            let c_path = CString::new(output.to_string_lossy().as_bytes()).unwrap();
            let mut handle = ptr::null_mut();
            unsafe {
                let open_result = player_core_open(c_path.as_ptr(), &mut handle);
                if open_result != 0 {
                    panic!(
                        "open {name}: {:?}",
                        open_path(output.to_string_lossy().as_ref()).err()
                    );
                }
                let mut info = player_info {
                    sample_rate: 0,
                    channels: 0,
                    duration_ms: 0,
                };
                assert_eq!(player_core_info(handle, &mut info), 0, "info {name}");
                assert!(
                    (900..=1_100).contains(&info.duration_ms),
                    "unexpected duration {} for {name}",
                    info.duration_ms
                );
                let mut pcm = vec![0.0f32; 4096 * info.channels as usize];
                let mut frames = 0u64;
                let mut nonzero = false;
                loop {
                    let count = player_core_read_f32(handle, pcm.as_mut_ptr(), 4096);
                    assert!(count >= 0, "decode {name}");
                    if count == 0 {
                        break;
                    }
                    for sample in &pcm[..count as usize * info.channels as usize] {
                        assert!(sample.is_finite(), "non-finite sample in {name}");
                        assert!(
                            sample.abs() <= 2.0,
                            "implausible sample amplitude in {name}"
                        );
                        nonzero |= sample.abs() > 0.000_1;
                    }
                    frames += count as u64;
                }
                assert!(
                    nonzero && frames > u64::from(info.sample_rate) / 2,
                    "too little decoded audio in {name}"
                );
                assert_eq!(player_core_seek_ms(handle, 500), 0, "seek {name}");
                let after_seek = player_core_read_f32(handle, pcm.as_mut_ptr(), 128);
                assert!(after_seek > 0, "decode after seek {name}: {after_seek}");
                player_core_close(handle);
            }
        }
        fs::remove_dir_all(directory).unwrap();
    }

    #[test]
    #[ignore = "requires CRYSTUNE_APE_FIXTURE to point to a real .ape fixture"]
    fn external_ape_fixture_decodes_cleanly() {
        let Ok(path) = std::env::var("CRYSTUNE_APE_FIXTURE") else {
            eprintln!("CRYSTUNE_APE_FIXTURE unavailable; skipping APE fixture test");
            return;
        };
        let c_path = CString::new(path.as_bytes()).unwrap();
        let mut handle = ptr::null_mut();
        unsafe {
            let open_result = player_core_open(c_path.as_ptr(), &mut handle);
            if open_result != 0 {
                panic!("open ape fixture: {:?}", open_path(&path).err());
            }
            let mut info = player_info {
                sample_rate: 0,
                channels: 0,
                duration_ms: 0,
            };
            assert_eq!(player_core_info(handle, &mut info), 0);
            assert!(info.sample_rate > 0);
            assert!(info.channels > 0);
            assert!(info.duration_ms > 0);
            let mut pcm = vec![0.0f32; 4096 * info.channels as usize];
            let mut frames = 0u64;
            let mut nonzero = false;
            loop {
                let count = player_core_read_f32(handle, pcm.as_mut_ptr(), 4096);
                assert!(count >= 0, "decode ape fixture");
                if count == 0 {
                    break;
                }
                for sample in &pcm[..count as usize * info.channels as usize] {
                    assert!(sample.is_finite());
                    assert!(sample.abs() <= 2.0);
                    nonzero |= sample.abs() > 0.000_1;
                }
                frames += count as u64;
            }
            assert!(nonzero);
            assert!(frames > u64::from(info.sample_rate) / 2);
            assert_eq!(player_core_seek_ms(handle, info.duration_ms / 2), 0);
            let after_seek = player_core_read_f32(handle, pcm.as_mut_ptr(), 128);
            assert!(after_seek > 0);
            player_core_close(handle);
        }
    }

    #[test]
    #[ignore = "requires ffmpeg and verifies tags plus embedded cover art"]
    fn ffmpeg_metadata_and_artwork_roundtrip() {
        if Command::new("ffmpeg").arg("-version").output().is_err() {
            eprintln!("ffmpeg unavailable; skipping metadata test");
            return;
        }
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let directory = std::env::temp_dir().join(format!("crystune-metadata-{nonce}"));
        fs::create_dir_all(&directory).unwrap();
        let source = directory.join("source.wav");
        let cover = directory.join("cover.png");
        let tagged = directory.join("tagged.mp3");
        fs::write(&source, tiny_stereo_wav(44_100)).unwrap();

        let cover_status = Command::new("ffmpeg")
            .args([
                "-hide_banner",
                "-loglevel",
                "error",
                "-y",
                "-f",
                "lavfi",
                "-i",
                "color=c=0x7c5cff:s=32x32",
                "-frames:v",
                "1",
            ])
            .arg(&cover)
            .status()
            .unwrap();
        assert!(cover_status.success(), "ffmpeg failed to create cover");

        let tagged_status = Command::new("ffmpeg")
            .args(["-hide_banner", "-loglevel", "error", "-y", "-i"])
            .arg(&source)
            .arg("-i")
            .arg(&cover)
            .args([
                "-map",
                "0:a",
                "-map",
                "1:v",
                "-c:a",
                "libmp3lame",
                "-b:a",
                "128k",
                "-c:v",
                "copy",
                "-id3v2_version",
                "3",
                "-metadata",
                "title=Crystune Metadata",
                "-metadata",
                "artist=Test Artist",
                "-metadata",
                "album=Test Album",
                "-metadata",
                "genre=Ambient",
                "-metadata",
                "track=3/12",
                "-metadata",
                "date=2026",
                "-metadata:s:v",
                "comment=Cover (front)",
                "-disposition:v:0",
                "attached_pic",
            ])
            .arg(&tagged)
            .status()
            .unwrap();
        assert!(
            tagged_status.success(),
            "ffmpeg failed to create tagged MP3"
        );

        let c_path = CString::new(tagged.to_string_lossy().as_bytes()).unwrap();
        let mut handle = ptr::null_mut();
        unsafe {
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            let mut metadata = player_metadata::default();
            assert_eq!(player_core_metadata(handle, &mut metadata), 0);
            assert_eq!(c_text(&metadata.title), "Crystune Metadata");
            let DecoderState::Symphonia(state) = &(*handle).state else {
                panic!()
            };
            assert!(state.packet_artwork.is_empty());
            assert_eq!(c_text(&metadata.artist), "Test Artist");
            assert_eq!(c_text(&metadata.album), "Test Album");
            assert_eq!(c_text(&metadata.genre), "Ambient");
            assert_eq!(metadata.track_number, 3);
            assert_eq!(metadata.track_total, 12);
            assert_eq!(metadata.year, 2026);
            assert!(metadata.artwork_size > 64);
            assert_eq!(c_text(&metadata.artwork_media_type), "image/png");
            let mut artwork = vec![0u8; metadata.artwork_size as usize];
            assert_eq!(
                player_core_artwork_copy(handle, artwork.as_mut_ptr(), artwork.len() as u64),
                artwork.len() as i64
            );
            assert_eq!(&artwork[..8], b"\x89PNG\r\n\x1a\n");
            let mut samples = [0f32; 512];
            assert!(player_core_read_f32(handle, samples.as_mut_ptr(), 256) > 0);
            let mut copy = vec![0xCC; artwork.len()];
            assert_eq!(
                player_core_artwork_copy(handle, copy.as_mut_ptr(), metadata.artwork_size - 1),
                -2
            );
            assert!(copy.iter().all(|&v| v == 0xCC));
            assert_eq!(
                player_core_artwork_copy(handle, copy.as_mut_ptr(), metadata.artwork_size),
                artwork.len() as i64
            );
            assert_eq!(copy, artwork);
            player_core_close(handle);
        }
        fs::remove_dir_all(directory).unwrap();
    }

    #[test]
    #[ignore = "requires ffmpeg and verifies MKV attachment cover art"]
    fn ffmpeg_mkv_attachment_cover_roundtrip() {
        if Command::new("ffmpeg").arg("-version").output().is_err() {
            eprintln!("ffmpeg unavailable; skipping mkv cover test");
            return;
        }
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let directory = std::env::temp_dir().join(format!("crystune-mkv-cover-{nonce}"));
        fs::create_dir_all(&directory).unwrap();
        let source = directory.join("source.wav");
        let cover = directory.join("cover.png");
        let tagged = directory.join("tagged.mkv");
        fs::write(&source, tiny_stereo_wav(44_100)).unwrap();

        let cover_status = Command::new("ffmpeg")
            .args([
                "-hide_banner",
                "-loglevel",
                "error",
                "-y",
                "-f",
                "lavfi",
                "-i",
                "color=c=0x7c5cff:s=32x32",
                "-frames:v",
                "1",
            ])
            .arg(&cover)
            .status()
            .unwrap();
        assert!(cover_status.success(), "ffmpeg failed to create cover");

        let tagged_status = Command::new("ffmpeg")
            .args(["-hide_banner", "-loglevel", "error", "-y", "-i"])
            .arg(&source)
            .args(["-attach"])
            .arg(&cover)
            .args([
                "-metadata:s:t",
                "mimetype=image/png",
                "-metadata:s:t",
                "filename=cover.png",
                "-c:a",
                "aac",
                "-b:a",
                "128k",
                "-metadata",
                "title=Crystune MKV Cover",
            ])
            .arg(&tagged)
            .status()
            .unwrap();
        assert!(
            tagged_status.success(),
            "ffmpeg failed to create tagged MKV"
        );

        let c_path = CString::new(tagged.to_string_lossy().as_bytes()).unwrap();
        let mut handle = ptr::null_mut();
        unsafe {
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            let mut metadata = player_metadata::default();
            assert_eq!(player_core_metadata(handle, &mut metadata), 0);
            assert!(metadata.artwork_size > 64);
            assert_eq!(c_text(&metadata.artwork_media_type), "image/png");
            let mut artwork = vec![0u8; metadata.artwork_size as usize];
            assert_eq!(
                player_core_artwork_copy(handle, artwork.as_mut_ptr(), artwork.len() as u64),
                artwork.len() as i64
            );
            assert_eq!(&artwork[..8], b"\x89PNG\r\n\x1a\n");
            let DecoderState::Symphonia(state) = &(*handle).state else {
                panic!()
            };
            assert!(state.packet_artwork.is_empty());
            let mut pcm = vec![0.0f32; 256];
            assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 128) > 0);
            player_core_close(handle);
        }
        fs::remove_dir_all(directory).unwrap();
    }

    #[test]
    fn open_failure_clears_output_handle() {
        let path = CString::new("Z:/definitely/missing/crystune.wav").unwrap();
        let mut handle = ptr::dangling_mut::<player_handle>();
        unsafe {
            assert!(player_core_open(path.as_ptr(), &mut handle) < 0);
            assert!(handle.is_null());
        }
    }

    fn check_chapter_fixture(name: &str, data: &[u8], expect_artwork: bool) {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-{nonce}-{name}"));
        fs::write(&path, data).unwrap();
        let c_path = CString::new(path.to_string_lossy().as_bytes()).unwrap();
        unsafe {
            let mut handle = ptr::null_mut();
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            assert_eq!(player_core_chapter_count(handle), 2);
            let mut chapters = vec![
                player_chapter {
                    start_ms: 0,
                    end_ms: 0,
                    title: [0; PLAYER_CHAPTER_TITLE_CAPACITY],
                };
                2
            ];
            assert_eq!(
                player_core_chapters_copy(handle, chapters.as_mut_ptr(), 2),
                2
            );
            assert_eq!(chapters[0].start_ms, 0);
            assert_eq!(chapters[1].start_ms, 500);
            assert_eq!(c_text(&chapters[0].title), "First");
            assert_eq!(c_text(&chapters[1].title), "Second");
            if expect_artwork {
                let mut metadata = player_metadata::default();
                assert_eq!(player_core_metadata(handle, &mut metadata), 0);
                assert!(metadata.artwork_size > 64);
                assert_eq!(c_text(&metadata.artwork_media_type), "image/png");
            }
            let mut pcm = [0.0f32; 256];
            assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 128) > 0);
            assert_eq!(player_core_seek_ms(handle, 500), 0);
            assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 128) > 0);
            player_core_close(handle);
        }
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn mkv_chapters_without_uids_decode_with_artwork() {
        check_chapter_fixture(
            "chapters.mka",
            include_bytes!("../tests/fixtures/mkv_chapters_without_uids.mka"),
            true,
        );
    }

    #[test]
    fn id3_chapters_mp3_roundtrip() {
        check_chapter_fixture(
            "chapters.mp3",
            include_bytes!("../tests/fixtures/id3_chapters.mp3"),
            false,
        );
    }

    #[test]
    fn reopen_rejects_a_changed_output_format() {
        // The host allocates buffers from the original info, for the whole handle lifetime.
        let path = concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/tests/fixtures/musepack_sv8.mpc"
        );
        let DecoderState::Musepack(mut state) = open_musepack_path(path).unwrap().state else {
            panic!("expected Musepack");
        };
        let original = state.decoder;
        state.info.channels = 1;
        assert!(reopen_musepack_decoder(&mut state).is_err());
        assert_eq!(state.decoder, original);
        state.info.channels = 2;
        state.info.sample_rate = 48_000;
        assert!(reopen_musepack_decoder(&mut state).is_err());
        assert_eq!(state.decoder, original);
        state.info.sample_rate = 44_100;
        seek_musepack_by_decode(&mut state, 22_050).unwrap();
        assert_eq!(unsafe { crystune_mpc_position(state.decoder) }, 22_050);
    }

    #[test]
    fn symphonia_reopen_preserves_the_host_audio_format() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-reopen-{nonce}.wav"));
        fs::write(&path, tiny_stereo_wav(4096)).unwrap();
        let mut handle = open_path(path.to_str().unwrap()).unwrap();
        let DecoderState::Symphonia(state) = &mut handle.state else {
            unreachable!()
        };
        state.eof = true;
        state.info.channels = 1;
        let result = unsafe { player_core_seek_ms(&mut handle, 0) };
        drop(handle);
        fs::remove_file(path).unwrap();
        assert!(result < 0);
    }

    #[test]
    fn musepack_sv8_fixture_decodes_and_seeks() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-musepack-{nonce}.mpc"));
        fs::write(&path, include_bytes!("../tests/fixtures/musepack_sv8.mpc")).unwrap();
        let c_path = CString::new(path.to_string_lossy().as_bytes()).unwrap();
        let mut handle = ptr::null_mut();

        unsafe {
            assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
            let mut info = player_info {
                sample_rate: 0,
                channels: 0,
                duration_ms: 0,
            };
            assert_eq!(player_core_info(handle, &mut info), 0);
            assert_eq!(info.sample_rate, 44_100);
            assert_eq!(info.channels, 2);
            assert!(info.duration_ms > 900);

            let mut output = vec![0.0f32; 4096 * info.channels as usize];
            let count = player_core_read_f32(handle, output.as_mut_ptr(), 4096);
            assert!(count > 0);
            assert!(output[..count as usize * info.channels as usize]
                .iter()
                .all(|sample| sample.is_finite() && sample.abs() <= 2.0));
            assert!(output[..count as usize * info.channels as usize]
                .iter()
                .any(|sample| sample.abs() > 0.000_1));

            assert_eq!(player_core_seek_ms(handle, 500), 0);
            let after_seek = player_core_read_f32(handle, output.as_mut_ptr(), 256);
            assert!(after_seek > 0);
            player_core_close(handle);
        }
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn copy_text_truncates_utf8_on_char_boundary() {
        let mut buf = [0 as c_char; 8];
        copy_text(&mut buf, "中文标题测试");
        assert_eq!(c_text(&buf), "中文");
    }

    #[test]
    fn parse_timestamp_ms_rejects_overflow_without_panic() {
        assert_eq!(parse_timestamp_ms("01:02"), Some(62_000));
        assert_eq!(parse_timestamp_ms("01:02:03"), Some(3_723_000));
        assert_eq!(parse_timestamp_ms("999999999999999999:59:59"), None);
    }

    #[test]
    fn malformed_mkv_rejects_oversized_binary_and_zero_sample_rate() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();

        let big_bin_path = std::env::temp_dir().join(format!("crystune-mkv-bigbin-{nonce}.mka"));
        // EBML ("matroska") + Segment(unknown) + Attachments + AttachedFile + FileData(size 32 MiB)
        let big_bin_bytes: &[u8] = &[
            0x1A, 0x45, 0xDF, 0xA3, 0x8B, // EBML size 11
            0x42, 0x82, 0x88, b'm', b'a', b't', b'r', b'o', b's', b'k', b'a', // DocType
            0x18, 0x53, 0x80, 0x67, 0xFF, // Segment unknown size
            0x19, 0x41, 0xA4, 0x69, 0x8A, // Attachments size 10
            0x61, 0xA7, 0x87, // AttachedFile size 7
            0x46, 0x5C, 0x12, 0x00, 0x00, 0x00, // FileData size = 33,554,432
        ];
        fs::write(&big_bin_path, big_bin_bytes).unwrap();
        assert!(open_path(big_bin_path.to_str().unwrap()).is_err());
        fs::remove_file(big_bin_path).unwrap();

        let zero_rate_path =
            std::env::temp_dir().join(format!("crystune-mkv-zerorate-{nonce}.mka"));
        let mut zero_rate_bytes = Vec::new();
        // TrackEntry: TrackType(3) + CodecID("A_PCM/INT/LIT", 15) + Audio(11) = 29 bytes
        let mut entry = Vec::new();
        entry.extend_from_slice(&[0x83, 0x81, 0x02]); // TrackType = 2
        entry.extend_from_slice(&[0x86, 0x8D]);
        entry.extend_from_slice(b"A_PCM/INT/LIT");
        entry.extend_from_slice(&[0xE1, 0x89]); // Audio size 9
        entry.extend_from_slice(&[0xB5, 0x84]); // SamplingFrequency f32 = 0.1 (rounds to 0)
        entry.extend_from_slice(&0.1f32.to_be_bytes());
        entry.extend_from_slice(&[0x9F, 0x81, 0x02]); // Channels = 2
        let entry_len = 0x80u8 | (entry.len() as u8);
        let tracks_len = 0x80u8 | ((entry.len() + 2) as u8);
        zero_rate_bytes.extend_from_slice(&[
            0x1A, 0x45, 0xDF, 0xA3, 0x8B, 0x42, 0x82, 0x88, b'm', b'a', b't', b'r', b'o', b's',
            b'k', b'a', 0x18, 0x53, 0x80, 0x67, 0xFF, 0x16, 0x54, 0xAE, 0x6B, tracks_len, 0xAE,
            entry_len,
        ]);
        zero_rate_bytes.extend_from_slice(&entry);
        fs::write(&zero_rate_path, &zero_rate_bytes).unwrap();
        assert!(open_path(zero_rate_path.to_str().unwrap()).is_err());
        fs::remove_file(zero_rate_path).unwrap();
    }

    #[test]
    fn musepack_concurrent_open_native_seek_and_corrupt_rejection() {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let path = std::env::temp_dir().join(format!("crystune-mpc-conc-{nonce}.mpc"));
        fs::write(&path, include_bytes!("../tests/fixtures/musepack_sv8.mpc")).unwrap();

        let workers: Vec<_> = (0..4)
            .map(|_| {
                let path = path.clone();
                std::thread::spawn(move || {
                    let c_path = CString::new(path.to_string_lossy().as_bytes()).unwrap();
                    let mut handle = ptr::null_mut();
                    unsafe {
                        assert_eq!(player_core_open(c_path.as_ptr(), &mut handle), 0);
                        let mut info = player_info {
                            sample_rate: 0,
                            channels: 0,
                            duration_ms: 0,
                        };
                        assert_eq!(player_core_info(handle, &mut info), 0);
                        let mut pcm = vec![0.0f32; 512 * info.channels as usize];
                        assert_eq!(player_core_seek_ms(handle, 500), 0);
                        assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 256) > 0);
                        assert_eq!(player_core_seek_ms(handle, 0), 0);
                        assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 256) > 0);
                        assert_eq!(player_core_seek_ms(handle, info.duration_ms), 0);
                        assert!(player_core_read_f32(handle, pcm.as_mut_ptr(), 256) >= 0);
                        player_core_close(handle);
                    }
                })
            })
            .collect();
        for worker in workers {
            worker.join().unwrap();
        }
        fs::remove_file(&path).unwrap();

        let corrupt_path = std::env::temp_dir().join(format!("crystune-mpc-bad-{nonce}.mpc"));
        fs::write(&corrupt_path, b"MPCKSH\x00\x00\x00").unwrap();
        assert!(open_path(corrupt_path.to_str().unwrap()).is_err());
        fs::remove_file(corrupt_path).unwrap();
    }
}
