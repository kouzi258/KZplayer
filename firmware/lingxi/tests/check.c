#include "board.h"
extern bool write_blank(unsigned addr,unsigned len,unsigned crc);
int main(void)
{
    board_init();
    audio_init();
    card_init();
    print_line("QtMusic Lingxi hardware check (speaker muted, media read only)");
    uint8_t first[8];
    nor_read(0,first,sizeof(first));
    unsigned tick=0,last=0;
    for(;;){
        audio_service(NULL);
        static char request[80];
        if(read_line(request,sizeof(request)) && hw.ram==1024 && hw.nor==0xef4017){
            unsigned part,addr,len,crc;
            if(sscanf(request,"STAGE %x %x %x",&addr,&len,&crc)==3){
                print_line(write_blank(addr,len,crc)?"STAGE VERIFIED":"STAGE REFUSED");
            }
            if (sscanf(request,"SNAP %u",&part)==1 && part<16) {
                nor_read(part*524288u,EXT_RAM,524288u);
                nor_read(part*524288u,EXT_RAM+524288u,524288u);
                print_line(memcmp(EXT_RAM,EXT_RAM+524288u,524288u)?"MISMATCH":"SNAP READY");
            }
        }
        if(now()-last>=1000){
            char buf[360];
            snprintf(buf,sizeof(buf),"t=%lu CD=%u sectors=%u LCD=D3:%08X 04:%08X RAM=%u KiB NOR=%06X first=%02X%02X%02X%02X codec=%04X chip=%02X%02X sdp=%02X vol=%02X DMA=%u keys=%u AB=%u",
                (unsigned long)now(),(unsigned)ON(GPIOD,6),hw.card,hw.lcdD3,hw.lcd04,hw.ram,hw.nor,
                first[0],first[1],first[2],first[3],hw.codec,codec_read(0xfd),codec_read(0xfe),codec_read(9),codec_read(0x32),hw.dma,read_keys(),(unsigned)GPIOA->IDR & 3u);
            print_line(buf);last=now();tick++;
            rgb(33,1,255);
            indicators(0,0,hw.card!=0,tick&1);
        }
    }
}
