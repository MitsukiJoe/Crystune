#include "musepack_bridge.h"

#include <stdlib.h>
#include <string.h>

#include <mpc/mpcdec.h>
#include "huffman.h"

unsigned long mpc_crc32(unsigned char* buf, int len);

struct crystune_mpc {
    crystune_mpc_callbacks callbacks;
    mpc_reader reader;
    mpc_demux* demux;
    mpc_streaminfo info;
    MPC_SAMPLE_FORMAT frame_buffer[MPC_DECODER_BUFFER_LENGTH];
    uint32_t frame_offset;
    uint32_t frame_count;
    uint64_t cursor;
};

static mpc_int32_t bridge_read(mpc_reader* reader, void* output, mpc_int32_t bytes) {
    crystune_mpc* decoder = (crystune_mpc*)reader->data;
    if (decoder == NULL || decoder->callbacks.read == NULL || output == NULL || bytes < 0) {
        return -1;
    }
    return decoder->callbacks.read(decoder->callbacks.ctx, output, bytes);
}

static mpc_bool_t bridge_seek(mpc_reader* reader, mpc_int32_t offset) {
    crystune_mpc* decoder = (crystune_mpc*)reader->data;
    if (decoder == NULL || decoder->callbacks.seek == NULL || offset < 0) return MPC_FALSE;
    return decoder->callbacks.seek(decoder->callbacks.ctx, offset) ? MPC_TRUE : MPC_FALSE;
}

static mpc_int32_t bridge_tell(mpc_reader* reader) {
    crystune_mpc* decoder = (crystune_mpc*)reader->data;
    if (decoder == NULL || decoder->callbacks.tell == NULL) return -1;
    return decoder->callbacks.tell(decoder->callbacks.ctx);
}

static mpc_int32_t bridge_size(mpc_reader* reader) {
    crystune_mpc* decoder = (crystune_mpc*)reader->data;
    if (decoder == NULL || decoder->callbacks.get_size == NULL) return -1;
    return decoder->callbacks.get_size(decoder->callbacks.ctx);
}

static mpc_bool_t bridge_can_seek(mpc_reader* reader) {
    (void)reader;
    return MPC_TRUE;
}

void crystune_mpc_global_init(void) {
    unsigned char empty = 0;
    huff_init_lut(LUT_DEPTH);
    (void)mpc_crc32(&empty, 0);
}

int32_t crystune_mpc_open_callbacks(const crystune_mpc_callbacks* callbacks, crystune_mpc** out) {
    crystune_mpc* decoder;
    if (out == NULL) return -1;
    *out = NULL;
    if (callbacks == NULL || callbacks->read == NULL || callbacks->seek == NULL ||
        callbacks->tell == NULL || callbacks->get_size == NULL) {
        return -1;
    }
    if (callbacks->get_size(callbacks->ctx) < 4) return -2;

    decoder = (crystune_mpc*)calloc(1, sizeof(*decoder));
    if (decoder == NULL) return -3;
    decoder->callbacks = *callbacks;
    decoder->reader.read = bridge_read;
    decoder->reader.seek = bridge_seek;
    decoder->reader.tell = bridge_tell;
    decoder->reader.get_size = bridge_size;
    decoder->reader.canseek = bridge_can_seek;
    decoder->reader.data = decoder;
    decoder->demux = mpc_demux_init(&decoder->reader);
    if (decoder->demux == NULL) {
        free(decoder);
        return -2;
    }
    mpc_demux_get_info(decoder->demux, &decoder->info);
    if (decoder->info.channels == 0 || decoder->info.channels > 2 ||
        decoder->info.sample_freq == 0) {
        mpc_demux_exit(decoder->demux);
        free(decoder);
        return -2;
    }
    *out = decoder;
    return 0;
}

void crystune_mpc_close(crystune_mpc* decoder) {
    if (decoder == NULL) return;
    if (decoder->demux != NULL) mpc_demux_exit(decoder->demux);
    free(decoder);
}

uint32_t crystune_mpc_sample_rate(const crystune_mpc* decoder) {
    return decoder != NULL ? decoder->info.sample_freq : 0;
}

uint16_t crystune_mpc_channels(const crystune_mpc* decoder) {
    return decoder != NULL ? (uint16_t)decoder->info.channels : 0;
}

uint64_t crystune_mpc_total_samples(const crystune_mpc* decoder) {
    mpc_int64_t len;
    if (decoder == NULL) return 0;
    len = mpc_streaminfo_get_length_samples((mpc_streaminfo*)&decoder->info);
    return len > 0 ? (uint64_t)len : 0;
}

uint64_t crystune_mpc_position(const crystune_mpc* decoder) {
    return decoder != NULL ? decoder->cursor : 0;
}

int32_t crystune_mpc_read_f32(crystune_mpc* decoder, float* output, uint32_t frames) {
    uint32_t produced = 0;
    if (decoder == NULL || output == NULL) return -1;
    while (produced < frames) {
        uint32_t available;
        uint32_t count;
        size_t samples;
        if (decoder->frame_offset >= decoder->frame_count) {
            mpc_frame_info frame;
            memset(&frame, 0, sizeof(frame));
            frame.buffer = decoder->frame_buffer;
            if (mpc_demux_decode(decoder->demux, &frame) != MPC_STATUS_OK) return -2;
            if (frame.bits == -1) break;
            if (frame.samples == 0) continue;
            decoder->frame_offset = 0;
            decoder->frame_count = frame.samples;
        }
        available = decoder->frame_count - decoder->frame_offset;
        count = available < frames - produced ? available : frames - produced;
        samples = (size_t)count * decoder->info.channels;
        memcpy(output + (size_t)produced * decoder->info.channels,
               decoder->frame_buffer + (size_t)decoder->frame_offset * decoder->info.channels,
               samples * sizeof(float));
        decoder->frame_offset += count;
        decoder->cursor += count;
        produced += count;
    }
    return (int32_t)produced;
}

int32_t crystune_mpc_seek(crystune_mpc* decoder, uint64_t frame) {
    uint64_t total;
    if (decoder == NULL || decoder->demux == NULL) return -1;
    total = crystune_mpc_total_samples(decoder);
    if (frame > total) frame = total;
    if (mpc_demux_seek_sample(decoder->demux, frame) != MPC_STATUS_OK) return -2;
    decoder->frame_offset = 0;
    decoder->frame_count = 0;
    decoder->cursor = frame;
    return 0;
}
