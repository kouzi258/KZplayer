#pragma once
#include "board.h"
#undef EXT_RAM
#undef ON
extern uint8_t qt_host_ram[1024*1024];
extern int qt_detached;
#define EXT_RAM qt_host_ram
#define ON(port,pin) (qt_detached)
