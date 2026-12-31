#pragma once
#include "library.h"

typedef struct {
    bool loaded, playing, remote, connected, pcPlaying;
    uint8_t led, repeat, volume, pcVolume, pcMeter;
    uint32_t pcPosition,pcDuration,heartbeat,pcLevelAt,volumeAt;
    unsigned index;
    uint32_t duration, timerMs, cueSeconds;
    char pcTitle[112];
    const char *failure;
} Player;
extern Player player;
void player_boot(void);
void player_tick(void);
void player_control(void);
void player_save(void);
const char *player_action(const char *command,int value,const char *id,int gain);
uint32_t position(void);
uint32_t remaining(void);
void player_remote(bool on);
bool is_playing(void);
unsigned current_volume(void);
void screen_init(void);
void screen_render(void);
void poll_serial(void);
void protocol_status(unsigned seq,const char *error);
