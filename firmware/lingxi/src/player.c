#include "player.h"
#include "decoder.h"

Player player;
static Decoder dec;
static bool eof;
static uint32_t savedAt,timerAt,cardAt,restoreUntil;
static unsigned cardState;
static uint32_t randomSeed;
static const char *const empty="empty",*const unavailable="no_codec";
static size_t read_cb(void *ctx,void *p,size_t n){return library_read(p,n);}
static int seek_cb(void *ctx,uint32_t n){return !library_seek(n);}
static bool start(bool play);
static void stop(void);
static void pause_local(void);
static bool open_track(unsigned index,uint32_t ms,bool play);
static bool advance(int dir,bool automatic);

bool is_playing(void){return player.remote?player.pcPlaying:player.playing;}
unsigned current_volume(void){return player.remote?player.pcVolume:player.volume;}
uint32_t remaining(void){return (player.timerMs+999)/1000;}
uint32_t position(void)
{
    if(player.remote)return player.pcPosition;
    if(!player.loaded)return 0;
    uint32_t t=decoder_ms(&dec,audio_queued());
    return t>player.duration?player.duration:t;
}

static unsigned mix(int16_t *buf,unsigned frames)
{
    if(!player.playing || eof)return 0;
    unsigned vol=player.volume;
    if(player.timerMs && player.timerMs<10000)vol=vol*player.timerMs/10000;
    unsigned n=decoder_fill(&dec,buf,frames,vol);
    if(n<frames)eof=true;
    return n;
}

static uint32_t read_pair(unsigned at){return backup_get(at)|((uint32_t)backup_get(at+1)<<16);}
static void write_pair(unsigned at,uint32_t value){backup_put(at,value);backup_put(at+1,value>>16);}
void player_save(void)
{
    if(!player.loaded || !lib.songs || player.remote || player.index>=lib.songs)return;
    unsigned start=(unsigned)lib.source*10;
    uint32_t id=identity(player.index),ms=position();
    uint16_t opts=player.volume | (player.led<<8) | (player.repeat<<12);
    backup_put(start,0);
    write_pair(start+1,id);write_pair(start+3,ms);
    backup_put(start+5,opts);
    write_pair(start+6,id^ms^opts^0x4c583134u);
    backup_put(start,0x514d);
    savedAt=now();
}
static void restore(void)
{
    if(!lib.songs){player.failure=empty;return;}
    unsigned start=(unsigned)lib.source*10;
    uint32_t id=read_pair(start+1),ms=read_pair(start+3);
    unsigned opts=backup_get(start+5);
    if(backup_get(start)==0x514d && read_pair(start+6)==(id^ms^opts^0x4c583134u)){
        if((opts&255)<=100)player.volume=opts&255;
        if(((opts>>8)&15)<=2)player.led=(opts>>8)&15;
        if((opts>>12)<=2)player.repeat=opts>>12;
        for(unsigned i=0;i<lib.songs;i++)if(identity(i)==id && open_track(i,ms,false))return;
    }
    for(unsigned i=0;i<lib.songs;i++) if(open_track(i,0,false))return;
    player.failure="no_playable_track";
}

static void stop(void)
{
    audio_clear();
    player.playing=false;player.loaded=false;player.duration=0;
    library_close();
    eof=false;
}
static bool start(bool play)
{
    if(!player.loaded || (play && !hw.codec))return false;
    player.playing=play;
    audio_enable(play);
    return true;
}
static bool open_track(unsigned index,uint32_t ms,bool play)
{
    if(index>=lib.songs)return false;
    stop();
    player.index=index;
    dec.io=(WavIo){NULL,read_cb,seek_cb};dec.rate=OUTPUT_RATE;
    if(!library_open(index,&dec.file)){player.failure="bad_file";return false;}
    player.duration=decoder_duration(&dec);
    if(ms>=player.duration)ms=0;
    if(!decoder_seek(&dec,ms)){player.failure="read_error";return false;}
    player.loaded=true;player.failure=NULL;
    return start(play);
}
static bool seek_local(uint32_t ms,bool play)
{
    if(!player.loaded || ms>=player.duration)return false;
    audio_clear();player.playing=false;eof=false;
    if(!decoder_seek(&dec,ms)){player.failure="read_error";return false;}
    return start(play);
}
static void pause_local(void)
{
    if(player.playing) {
        uint32_t ms=position();
        seek_local(ms>=player.duration?0:ms,false);
    }
    player_save();
}
void player_remote(bool on)
{
    if(on==player.remote)return;
    if(on){pause_local();player.timerMs=0;}
    player.remote=on;player.pcMeter=0;
}
static bool advance(int dir,bool automatic)
{
    if(!lib.songs)return false;
    Playlist *l=&lib.data->lists[lib.data->tracks[player.index].list];
    unsigned k=player.index-l->first;
    if(automatic && player.repeat==1)dir=0;
    else if(player.repeat==2 && l->count>1){
        randomSeed=randomSeed*1664525+1013904223+now();
        dir=1+randomSeed%(l->count-1);
    }
    k=(k+l->count+dir)%l->count;
    for(unsigned i=0;i<l->count;i++){
        if(open_track(l->first+k,0,true)){player_save();return true;}
        if(lib.ioError)break;
        k=(k+1)%l->count;
    }
    return false;
}

static const char *switch_source(enum Source source)
{
    bool remote=player.remote;
    enum Source old=lib.source;
    bool wasPlaying=player.playing;
    player_save();stop();player_remote(false);
    if(!library_mount(source)) {
        if(!library_mount(old))library_auto();
        restore();
        if(remote)player_remote(true);
        if(wasPlaying)start(true);
        return "no_media";
    }
    restore();
    return player.loaded?NULL:empty;
}

const char *player_action(const char *cmd,int n,const char *id,int gain)
{
    if(!strcmp(cmd,"LED")){
        if(n<0||n>2)return "range";
        player.led=n;
    } else if(!strcmp(cmd,"PC")){
        if(!player.connected)return "pc_offline";
        player_remote(true);
    } else if(!strcmp(cmd,"SOURCE")){
        if(n<0||n>2)return "range";
        return switch_source((enum Source)n);
    } else if(!strcmp(cmd,"LOCAL")) {
        player_remote(false);
    } else if(!strcmp(cmd,"HANDOFF")) {
        int i=library_find(id);
        if(i<0)return "missing";
        if(n<0 || gain<0 || gain>100)return "range";
        if(!hw.codec)return unavailable;
        bool oldRemote=player.remote;
        unsigned previous=player.index, before=oldRemote?decoder_ms(&dec,0):position();
        bool resume=player.playing;
        player_remote(false);
        if(!open_track((unsigned)i,0,false) || (uint32_t)n>=player.duration || !seek_local(n,false)){
            open_track(previous,before,resume);player_remote(oldRemote);
            return "not_ready";
        }
        player.volume=gain;
        player.timerMs=0;
        if(!start(true))return "not_ready";
    } else if(!strcmp(cmd,"VOLUME")){
        if(n<0 || n>100)return "range";
        player.volume=n;player.volumeAt=now();
    } else if(!strcmp(cmd,"TIMER")){
        if(n<0 || n>86400)return "range";
        if(player.remote && n)return "local_only";
        player.timerMs=(unsigned)n*1000;timerAt=now();
    } else if(!strcmp(cmd,"REPEAT")){
        if(n<0||n>2)return "range";
        player.repeat=n;
    } else if(!strcmp(cmd,"PLAY")){
        if(!hw.codec)return unavailable;
        if(!player.loaded)return empty;
        player_remote(false);
        if(!player.playing && (eof || position()>=player.duration))seek_local(0,false);
        if(!start(true))return empty;
    } else if(!strcmp(cmd,"PAUSE")){
        if(player.remote)return "local_only";
        pause_local();
    } else if(!strcmp(cmd,"NEXT") || !strcmp(cmd,"PREV")){
        if(!hw.codec)return unavailable;
        player_remote(false);
        if(!advance(cmd[0]=='N'?1:-1,false))return "bad_file";
    } else if(!strcmp(cmd,"LIST") || !strcmp(cmd,"TRACK")){
        const bool list=cmd[0]=='L';
        if(n<1 || (unsigned)n>(list?lib.lists:lib.songs))return "range";
        if(!hw.codec)return unavailable;
        player_remote(false);
        unsigned i=list?lib.data->lists[n-1].first:(unsigned)(n-1);
        if(!open_track(i,0,true))return "bad_file";
    } else if(!strcmp(cmd,"SEEK")){
        if(player.remote)return "local_only";
        if(n<0 || !seek_local(n,player.playing))return "range";
    } else return "unknown";
    player_save();
    return NULL;
}

static void dispatch_button(unsigned k,bool held)
{
    if(held && k==1) {
        player_remote(!player.remote && player.connected);
        return;
    }
    if(held && k==3) {player_action("LED",(player.led+1)%3,NULL,0);return;}
    if(held && k==4 && !player.remote){player_action("TIMER",player.timerMs?0:1800,NULL,0);return;}
    if(player.remote){
        const char *messages[]={"K1 prev","K1 toggle","K1 next","K1 mode","K1 toggle"};
        if(held && (k==0||k==2))print_line(k?"K1 forward":"K1 rewind");
        else print_line(messages[k]);
    }else if(held && (k==0||k==2)){
        int pos=(int)position()+(k?10000:-10000);
        if(pos<0)pos=0;
        if((unsigned)pos>=player.duration)pos=player.duration>500?player.duration-500:0;
        player_action("SEEK",pos,NULL,0);
    }else if(k==0||k==2)player_action(k?"NEXT":"PREV",0,NULL,0);
    else if(k==3 && lib.songs) {
        unsigned list=lib.data->tracks[player.index].list;
        if(lib.lists>1)player_action("LIST",(list+1)%lib.lists+1,NULL,0);
        else player_action("REPEAT",(player.repeat+1)%3,NULL,0);
    }else player_action(player.playing?"PAUSE":"PLAY",0,NULL,0);
}

void player_control(void)
{
    static uint8_t last,stable,held;
    static uint32_t edge,press[5];
    uint32_t t=now();
    uint8_t raw=read_keys();
    if(raw!=last){last=raw;edge=t;}
    if(t-edge>=20){
        for(unsigned k=0;k<5;k++){
            uint8_t mask=1u<<k;
            if((raw^stable)&mask){
                if(raw&mask)press[k]=t;
                else {
                    if(!(held&mask))dispatch_button(k,false);
                    held&=~mask;
                }
            }else if((raw&mask) && !(held&mask) && t-press[k]>=700){
                held|=mask;dispatch_button(k,true);
            }
        }
        stable=raw;
    }
    int steps=read_encoder();
    if(steps){
        int v=(int)current_volume()+steps*3;
        if(v<0)v=0;
        if(v>100)v=100;
        if(player.remote){
            char b[32];snprintf(b,sizeof(b),"K1 volume %d",v);
            print_line(b);player.pcVolume=v;player.volumeAt=now();
        }else player_action("VOLUME",v,NULL,0);
    }
}

void player_boot(void)
{
    player.volume=24;player.led=1;player.volumeAt=now()-1200;
    cardState=ON(GPIOD,6);
    if(library_auto())restore();else player.failure=empty;
    timerAt=savedAt=now();
    restoreUntil=now();
}

void player_tick(void)
{
    audio_service(mix);
    uint32_t t=now();
    if(player.connected && t-player.heartbeat>3200){
        player.connected=false;
        if(player.remote)player_remote(false);
    }
    if(player.timerMs){
        uint32_t elapsed=t-timerAt;
        if(elapsed>=player.timerMs) {player.timerMs=0;pause_local();}
        else player.timerMs-=elapsed;
    }
    timerAt=t;
    if(player.playing && eof && !audio_queued()){
        if(dec.error || lib.ioError){stop();player.failure="read_error";}
        else advance(1,true);
    }
    if(player.playing && t-savedAt>=5000)player_save();
    unsigned cd=ON(GPIOD,6);
    if(cardState!=cd){cardState=cd;cardAt=t;restoreUntil=t+400;}
    if(cardAt && (int32_t)(t-restoreUntil)>=0){
        cardAt=0;
        if(cardState && lib.source==SRC_TF) {
            bool remote=player.remote;
            stop();library_auto();restore();player_remote(remote);
        }else if(!cardState && !player.playing && !player.remote) switch_source(SRC_TF);
    }
    static uint32_t ledTime;
    if(t-ledTime>=42){
        ledTime=t;
        uint8_t level=player.remote?(t-player.pcLevelAt<=300?player.pcMeter:0):audio_level();
        rgb(level,player.led,t-player.volumeAt<900?current_volume():255);
        indicators(player.remote,is_playing(),lib.source==SRC_TF,player.failure||!hw.codec);
    }
}
