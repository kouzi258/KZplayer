#ifndef QTMH_WAV_FILE_H
#define QTMH_WAV_FILE_H

#include <stddef.h>
#include <stdint.h>

/* Return the number of bytes read; seek returns 0 on success. */
typedef struct {
    void *context;
    size_t (*read)(void *context, void *destination, size_t bytes);
    int (*seek)(void *context, uint32_t absolute_offset);
} WavIo;

typedef struct {
    uint32_t sample_rate;
    uint32_t data_offset;
    uint32_t data_bytes;
    uint16_t channels;
    uint16_t bytes_per_frame; /* block alignment for IMA */
    uint16_t format;
    uint16_t frames_per_block;
    uint32_t frames;
} WavFile;

/* PCM16 mono/stereo or mono IMA ADPCM. The stream is left at data_offset. */
int wav_open(WavIo *io, WavFile *file);

/* Clamp milliseconds to the data chunk and align to a complete PCM frame. */
uint32_t wav_seek_offset(const WavFile *file, uint32_t milliseconds);

#endif
