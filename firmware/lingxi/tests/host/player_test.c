/* Firmware sources run unmodified on a host. Only physical I/O is replaced. */
#include "player.h"
#include <assert.h>
#include <stdlib.h>
#include <inttypes.h>

uint8_t qt_host_ram[1024*1024] __attribute__((aligned(8)));
int qt_detached;
const uint8_t disk_start[1]={0},disk_end[1]={0};
struct hardware hw={.ram=1024,.codec=0x8311,.lcd=0x9341};
static FILE *card;
static unsigned time_ms,reads,large_reads,used,buttons;
static int wheel,peak;
static char last[1360];
static uint16_t bk[32];

void print_line(const char *s){snprintf(last,sizeof(last),"%s",s);}
uint32_t HAL_GetTick(void){return time_ms;}
uint16_t backup_get(unsigned i){assert(i<32);return bk[i];}
void backup_put(unsigned i,uint16_t v){assert(i<32);bk[i]=v;}
bool card_init(void){return card!=NULL && !qt_detached;}
bool card_read(uint8_t *p,uint32_t sector,unsigned count){
    assert(!((uintptr_t)p&3));
    assert(count && count<=8 && sector<hw.card && count<=hw.card-sector);
    ++reads;large_reads+=count>1;
    return !qt_detached && !fseek(card,(long)sector*512,SEEK_SET) && fread(p,512,count,card)==count;
}
void nor_read(uint32_t a,uint8_t *p,unsigned n){assert(!"unexpected flash read");}
int read_encoder(void){int n=wheel;wheel=0;return n;}
uint8_t read_keys(void){return buttons;}
void audio_clear(void){}
void audio_enable(bool on){}
uint32_t audio_queued(void){return 0;}
uint8_t audio_level(void){return 30;}
void rgb(uint8_t a,uint8_t b,uint8_t c){}
void indicators(bool r,bool p,bool c,bool err){}
void audio_service(Mixer mix){
    int16_t samples[1024];
    unsigned n=mix(samples,ARRAY_SIZE(samples));
    assert(n<=ARRAY_SIZE(samples));
    for(unsigned i=0;i<n;i++)if(abs(samples[i])>peak)peak=abs(samples[i]);
    used+=n;
}
static void step(unsigned dt){time_ms+=dt;player_control();}
static void key(unsigned index,bool hold){
    buttons=1u<<index;step(1);step(21);step(hold?705:35);
    buttons=0;step(1);step(23);
}
static void check(bool ok,const char *why){if(!ok){fprintf(stderr,"FAILED: %s\n",why);exit(2);}}
int main(int argc,char **argv)
{
    check(argc==2,"pass FAT image");
    card=fopen(argv[1],"rb");check(card!=NULL,"open file");
    fseek(card,0,SEEK_END);hw.card=ftell(card)/512;
    player_boot();
    check(lib.source==SRC_TF && player.loaded && !player.playing,"mount card and resume paused");
    check(lib.lists==2 && lib.songs==3,"two lists and three indexed songs");
    check(lib.cues>=1 && lib.fontSize>0 && strlen(lib.data->tracks[0].id)==64,"font, ID and LRC");
    check(library_find(lib.data->tracks[0].id)==0,"lookup ID");
    key(4,false);check(player.playing,"knob play");
    for(int i=0;i<45;i++){time_ms+=22;player_tick();}
    check(peak && used && position()>800,"non-silent decoded PCM");
    key(1,false);check(!player.playing,"pause");
    unsigned ms=position();player_save();player_boot();
    check(!player.playing && position()+2>=ms && position()<=ms+2,"resume position");
    key(2,false);check(player.index==1,"next");
    key(0,false);check(player.index==0,"previous");
    key(3,false);check(player.index==2,"next playlist");
    key(3,true);check(player.led==2,"long LED button");
    key(4,true);check(remaining()==1800,"start local timer");
    key(4,true);check(!remaining(),"cancel timer");
    int vol=player.volume;wheel=2;step(1);check(player.volume==vol+6,"two clockwise notches");
    wheel=-2;step(1);check(player.volume==vol,"counterclockwise");
    player.connected=true;player.heartbeat=time_ms;player.pcVolume=44;
    key(1,true);check(player.remote && !player.playing,"remote mode");
    const char *events[]={"K1 prev","K1 toggle","K1 next","K1 mode","K1 toggle"};
    for(unsigned i=0;i<5;i++){last[0]=0;key(i,false);check(!strcmp(last,events[i]),"remote key mapping");}
    key(0,true);check(!strcmp(last,"K1 rewind"),"rewind");
    key(2,true);check(!strcmp(last,"K1 forward"),"forward");
    wheel=1;step(1);check(!strcmp(last,"K1 volume 47"),"PC volume");
    time_ms+=3300;player_tick();check(!player.connected && !player.remote,"disconnect");
    check(!player_action("TRACK",1,NULL,0),"first track");
    check(!player_action("SEEK",player.duration-150,NULL,0),"seek near end");
    for(unsigned i=0;i<12 && player.index==0;i++)player_tick();
    check(player.index==1 && player.playing,"auto advance");
    check(!player_action("TIMER",1,NULL,0),"set timer");
    time_ms+=1001;player_tick();check(!player.playing && !remaining(),"stop after deadline");
    check(large_reads && peak,"multisector audio");
    printf("PASS FAT image %" PRIu32 " sectors, %u lists, %u tracks, %u reads (%u multiblock), peak %d. Controls, timer, disconnect, resume passed.\n",
           (uint32_t)hw.card,lib.lists,lib.songs,reads,large_reads,peak);
    library_close();fclose(card);return 0;
}
