#pragma once
#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#define PIN(n) (1u<<(n))
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define OUT_HIGH(port,n) ((port)->BSRR = PIN(n))
#define OUT_LOW(port,n) ((port)->BRR = PIN(n))
#define ON(port,n) (((port)->IDR & PIN(n)) != 0)
#define EXT_RAM ((uint8_t *)0x60000000u)
#define LCD_CMD (*(volatile uint16_t *)0x64000000u)
#define LCD_DATA (*(volatile uint16_t *)0x64100000u)
#define OUTPUT_RATE 46875u

extern struct hardware {
    unsigned lcd, lcd04, lcdD3, nor, ram, codec, card, dma, underruns, rxDropped, txDropped;
} hw;
static inline uint32_t now(void) {return HAL_GetTick();}
void board_init(void);
void print_line(const char *s);
bool read_line(char *line, size_t size);
void rgb(uint8_t energy, uint8_t style, uint8_t volume);
void indicators(bool remote,bool playing,bool card,bool error);
int read_encoder(void);
uint8_t read_keys(void);
bool codec_write(uint8_t reg,uint8_t value);
int codec_read(uint8_t reg);
void audio_init(void);
typedef unsigned (*Mixer)(int16_t *dst, unsigned frames);
void audio_service(Mixer mix);
void audio_enable(bool on);
void audio_clear(void);
uint32_t audio_queued(void);
uint8_t audio_level(void);
void nor_read(uint32_t addr, uint8_t *data, unsigned length);
bool card_init(void);
bool card_read(uint8_t *data,uint32_t sector,unsigned count);
uint16_t backup_get(unsigned i);
void backup_put(unsigned i,uint16_t value);
