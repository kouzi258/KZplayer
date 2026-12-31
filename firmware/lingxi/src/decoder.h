#pragma once
#include "wav_file.h"
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    WavIo io;
    WavFile file;
    uint32_t offset,remain,decoded,phase,played,rate;
    unsigned pos,valid,block;
    int first,next,predictor,step;
    uint8_t pair;
    bool error;
    uint8_t buffer[4096] __attribute__((aligned(4)));
} Decoder;
bool decoder_seek(Decoder *d, uint32_t ms);
unsigned decoder_fill(Decoder *d, int16_t *dst,unsigned frames,unsigned volume);
uint32_t decoder_ms(const Decoder *d,unsigned pending);
uint32_t decoder_duration(const Decoder *d);
