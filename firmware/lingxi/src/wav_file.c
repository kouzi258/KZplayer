#include "wav_file.h"

#include <string.h>

static uint16_t little16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t little32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int wav_open(WavIo *io, WavFile *file)
{
    uint8_t header[16];
    uint32_t position = 12;
    uint32_t riff_end;
    uint8_t have_format = 0;
    unsigned int chunks;

    if (io == NULL || file == NULL || io->read == NULL || io->seek == NULL) return 0;
    memset(file, 0, sizeof(*file));
    if (io->seek(io->context, 0) != 0 ||
        io->read(io->context, header, 12) != 12 ||
        memcmp(header, "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0) return 0;
    riff_end = little32(header + 4);
    if (riff_end < 36U || riff_end > UINT32_MAX - 8U) return 0;
    riff_end += 8U;

    for (chunks = 0; chunks < 64U && position <= riff_end - 8U; ++chunks) {
        uint32_t bytes;
        uint32_t data_start;
        uint32_t next;
        if (io->seek(io->context, position) != 0 ||
            io->read(io->context, header, 8) != 8) return 0;
        bytes = little32(header + 4);
        data_start = position + 8U;
        if (bytes > riff_end - data_start) return 0;
        next = data_start + bytes;
        if ((bytes & 1U) != 0U && next < riff_end) ++next;

        if (memcmp(header, "fmt ", 4) == 0) {
            uint16_t format;
            uint16_t bits;
            uint32_t byte_rate;
            if (bytes < 16U || io->read(io->context, header, 16) != 16) return 0;
            format = little16(header);
            file->channels = little16(header + 2);
            file->sample_rate = little32(header + 4);
            byte_rate = little32(header + 8);
            file->bytes_per_frame = little16(header + 12);
            bits = little16(header + 14);
            if (file->sample_rate<8000 || file->sample_rate>48000) return 0;
            file->format=format;
            if (format==1) {
                if (bits!=16 || (file->channels!=1 && file->channels!=2) ||
                    file->bytes_per_frame!=file->channels*2 ||
                    byte_rate!=file->sample_rate*file->bytes_per_frame) return 0;
                file->frames_per_block=1;
            } else if(format==0x11 && bits==4 && file->channels==1 &&
                      file->bytes_per_frame>=8 && file->bytes_per_frame<=4096) {
                if(bytes<20 || io->read(io->context,header,4)!=4 || little16(header)<2) return 0;
                file->frames_per_block=little16(header+2);
                if(file->frames_per_block!=1+2*(file->bytes_per_frame-4)) return 0;
            } else return 0;
            have_format = 1;
        } else if (memcmp(header, "data", 4) == 0) {
            if (!have_format) return 0;
            file->data_offset = data_start;
            file->data_bytes = bytes - (bytes % file->bytes_per_frame);
            uint64_t count=(uint64_t)(file->data_bytes/file->bytes_per_frame)*file->frames_per_block;
            if (!count || count>UINT32_MAX) return 0;
            file->frames=(uint32_t)count;
            return io->seek(io->context, file->data_offset) == 0;
        }
        position = next;
    }
    return 0;
}

uint32_t wav_seek_offset(const WavFile *file, uint32_t milliseconds)
{
    uint64_t target;
    uint32_t bounded;
    if (file == NULL || file->bytes_per_frame == 0U || file->sample_rate == 0U) return 0;
    target = ((uint64_t)milliseconds * file->sample_rate / 1000U) /
             (file->frames_per_block ? file->frames_per_block : 1u) * file->bytes_per_frame;
    bounded = target > file->data_bytes ? file->data_bytes : (uint32_t)target;
    bounded -= bounded % file->bytes_per_frame;
    return file->data_offset + bounded;
}
