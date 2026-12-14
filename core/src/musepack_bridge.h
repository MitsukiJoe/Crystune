#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct crystune_mpc crystune_mpc;

typedef struct crystune_mpc_callbacks {
    int32_t (*read)(void* ctx, void* output, int32_t bytes);
    int32_t (*seek)(void* ctx, int32_t offset);
    int32_t (*tell)(void* ctx);
    int32_t (*get_size)(void* ctx);
    void* ctx;
} crystune_mpc_callbacks;

void crystune_mpc_global_init(void);
int32_t crystune_mpc_open_callbacks(const crystune_mpc_callbacks* callbacks, crystune_mpc** out);
void crystune_mpc_close(crystune_mpc* decoder);
uint32_t crystune_mpc_sample_rate(const crystune_mpc* decoder);
uint16_t crystune_mpc_channels(const crystune_mpc* decoder);
uint64_t crystune_mpc_total_samples(const crystune_mpc* decoder);
uint64_t crystune_mpc_position(const crystune_mpc* decoder);
int32_t crystune_mpc_read_f32(crystune_mpc* decoder, float* output, uint32_t frames);
int32_t crystune_mpc_seek(crystune_mpc* decoder, uint64_t frame);

#ifdef __cplusplus
}
#endif
