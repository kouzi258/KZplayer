#pragma once
#include "board.h"
#include "ff.h"
#include "wav_file.h"

enum Source { SRC_TF, SRC_NOR, SRC_DEMO };
enum { MAX_TRACKS=512, MAX_LISTS=24, MAX_FILE=100, MAX_PATH_UNITS=224, MAX_LYRICS=768 };
typedef struct {
    TCHAR folder[MAX_FILE];
    char title[64];
    uint16_t first, count;
} Playlist;
typedef struct {
    TCHAR file[MAX_FILE];
    char id[65],title[112];
    uint16_t list;
} Song;
typedef struct {
    uint32_t time;
    uint16_t offset;
} Cue;
typedef struct {
    Playlist lists[MAX_LISTS];
    Song tracks[MAX_TRACKS];
    Cue cues[MAX_LYRICS];
    char lyrics[65536];
    uint8_t font[192*1024];
} Records;
typedef struct {
    Records *data;
    unsigned songs,lists,cues,fontSize;
    enum Source source;
    bool ioError;
} Library;
extern Library lib;
bool library_mount(enum Source source);
bool library_auto(void);
bool library_open(unsigned index, WavFile *file);
void library_close(void);
bool library_seek(uint32_t offset);
size_t library_read(void *data, size_t bytes);
int library_find(const char *id);
const char *lyric_at(uint32_t ms,int ahead);
uint32_t identity(unsigned index);
const char *source_name(void);
