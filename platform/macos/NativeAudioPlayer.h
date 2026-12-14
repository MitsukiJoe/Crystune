#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct native_audio_player native_audio_player;

enum native_audio_state {
    NATIVE_AUDIO_STOPPED = 0,
    NATIVE_AUDIO_STARTING = 1,
    NATIVE_AUDIO_PLAYING = 2,
    NATIVE_AUDIO_PAUSED = 3,
    NATIVE_AUDIO_ENDED = 4,
    NATIVE_AUDIO_ERROR = 5
};

native_audio_player* native_audio_player_create(void);
uint64_t native_audio_player_cancel_pending(native_audio_player* player);
uint64_t native_audio_player_current_request(const native_audio_player* player);
int32_t native_audio_player_start(native_audio_player* player, const char* path_utf8);
int32_t native_audio_player_start_for_request(native_audio_player* player,
                                               const char* path_utf8, uint64_t request);
// Seek before prebuffering so reopening a finished track never plays its intro.
int32_t native_audio_player_start_at_for_request(native_audio_player* player,
                                                 const char* path_utf8, uint64_t position_ms,
                                                 uint64_t request);
void native_audio_player_stop(native_audio_player* player);
void native_audio_player_request_paused(native_audio_player* player, uint64_t request,
                                         int32_t paused);
int32_t native_audio_player_pause_requested(const native_audio_player* player);
int32_t native_audio_player_apply_requested_pause(native_audio_player* player);
int32_t native_audio_player_set_paused(native_audio_player* player, int32_t paused);
int32_t native_audio_player_seek(native_audio_player* player, uint64_t position_ms);
int32_t native_audio_player_seek_for_request(native_audio_player* player,
                                             uint64_t position_ms, uint64_t request);
void native_audio_player_set_volume(native_audio_player* player, float volume);
int32_t native_audio_player_state(const native_audio_player* player);
int32_t native_audio_player_last_error(const native_audio_player* player);
uint64_t native_audio_player_duration_ms(const native_audio_player* player);
uint64_t native_audio_player_position_ms(const native_audio_player* player);
uint32_t native_audio_player_sample_rate(const native_audio_player* player);
uint16_t native_audio_player_channels(const native_audio_player* player);
const char* native_audio_player_title(const native_audio_player* player);
const char* native_audio_player_artist(const native_audio_player* player);
const char* native_audio_player_album(const native_audio_player* player);
const char* native_audio_player_genre(const native_audio_player* player);
const char* native_audio_player_artwork_media_type(const native_audio_player* player);
uint32_t native_audio_player_track_number(const native_audio_player* player);
uint32_t native_audio_player_track_total(const native_audio_player* player);
uint16_t native_audio_player_year(const native_audio_player* player);
uint64_t native_audio_player_artwork_size(const native_audio_player* player);
int64_t native_audio_player_artwork_copy(const native_audio_player* player,
                                         uint8_t* out, uint64_t capacity);
void native_audio_player_destroy(native_audio_player* player);

#ifdef __cplusplus
}
#endif
