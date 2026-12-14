#ifndef PLAYER_CORE_H
#define PLAYER_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct player_handle player_handle;

typedef struct player_info {
    uint32_t sample_rate;
    uint16_t channels;
    uint64_t duration_ms;
} player_info;

#define PLAYER_METADATA_TEXT_CAPACITY 256
#define PLAYER_METADATA_GENRE_CAPACITY 128
#define PLAYER_METADATA_MIME_CAPACITY 64
#define PLAYER_CHAPTER_TITLE_CAPACITY 128

typedef struct player_metadata {
    char title[PLAYER_METADATA_TEXT_CAPACITY];
    char artist[PLAYER_METADATA_TEXT_CAPACITY];
    char album[PLAYER_METADATA_TEXT_CAPACITY];
    char genre[PLAYER_METADATA_GENRE_CAPACITY];
    char artwork_media_type[PLAYER_METADATA_MIME_CAPACITY];
    uint32_t track_number;
    uint32_t track_total;
    uint32_t disc_number;
    uint32_t disc_total;
    uint16_t year;
    uint64_t artwork_size;
} player_metadata;

typedef struct player_chapter {
    uint64_t start_ms;
    uint64_t end_ms;
    char title[PLAYER_CHAPTER_TITLE_CAPACITY];
} player_chapter;

/* Returns 0 on success. `path_utf8` must be UTF-8 on both platforms. */
int32_t player_core_open(const char *path_utf8, player_handle **out_handle);
int32_t player_core_info(const player_handle *handle, player_info *out_info);
int32_t player_core_metadata(const player_handle *handle,
                             player_metadata *out_metadata);
/* Copies the encoded embedded image and returns bytes copied, 0 if absent. */
/* Returns -2 when `capacity` is smaller than `artwork_size`. */
int64_t player_core_artwork_copy(const player_handle *handle, uint8_t *out,
                                uint64_t capacity);
int32_t player_core_chapter_count(const player_handle *handle);
/* Copies up to `capacity` chapters. Returns count written, or -2 if too small. */
int32_t player_core_chapters_copy(const player_handle *handle,
                                  player_chapter *out, uint32_t capacity);
/* Decodes at most `max_frames` into interleaved float32 PCM. Returns frames. */
/* Returns frames, 0 at clean EOF, or a negative error code. */
int32_t player_core_read_f32(player_handle *handle, float *out_interleaved,
                             uint32_t max_frames);
int32_t player_core_position_ms(const player_handle *handle,
                                uint64_t *out_position_ms);
int32_t player_core_seek_ms(player_handle *handle, uint64_t position_ms);
void player_core_close(player_handle *handle);

#ifdef __cplusplus
}
#endif
#endif
