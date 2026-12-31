#include "player.h"

int main(void)
{
    board_init();
    audio_init();
    player_boot();
    screen_init();
    print_line("LXB1 QtMusic.Lingxi 1");
    for(;;){
        player_tick();
        poll_serial();
        player_control();
        player_tick();
        screen_render();
    }
}
