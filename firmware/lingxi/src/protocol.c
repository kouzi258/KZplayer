#include "player.h"
#include <stdlib.h>
#include <limits.h>

/* One request per UART line. A zero sequence number is reserved for telemetry.
   Only the fixed command vocabulary below reaches the player. */
static void quote(char *out,size_t size,const char *in)
{
    size_t used=0;
    if(in) while(*in && used+2<size){
        unsigned char c=(unsigned char)*in;
        unsigned n=c<128?1:c>=240?4:c>=224?3:c>=192?2:0;
        if(!n || c<32 || c==127){in++;continue;}
        if(used+n+1>=size)break;
        if(c=='"' || c=='\\')out[used++]='\\';
        for(unsigned j=0;j<n && *in;j++)out[used++]=*in++;
    }
    out[used]=0;
}
void protocol_status(unsigned seq,const char *error)
{
    static char reply[1360];
    char title[152],list[88],lyric[128];
    Song *song=lib.songs?&lib.data->tracks[player.index]:NULL;
    unsigned k=song?song->list:0;
    quote(title,sizeof(title),player.remote?player.pcTitle:song?song->title:"");
    quote(list,sizeof(list),song?lib.data->lists[k].title:"");
    quote(lyric,sizeof(lyric),player.remote?"":lyric_at(position(),0));
    int n=snprintf(reply,sizeof(reply),
        "{\"device\":\"LX1\",\"seq\":%u,\"ok\":%s,\"error\":\"%s\","
        "\"mode\":\"%s\",\"source\":\"%s\",\"playing\":%u,\"volume\":%u,\"localVolume\":%u,"
        "\"track\":%u,\"count\":%u,\"list\":%u,\"lists\":%u,\"position\":%u,\"duration\":%u,"
        "\"sleep\":%u,\"led\":%u,\"repeat\":%u,\"tf\":%u,\"codec\":%u,\"lcd\":%u,"
        "\"dma\":%u,\"underruns\":%u,\"peak\":%u,\"lost\":%u,\"cues\":%u,\"keys\":%u,"
        "\"fault\":\"%s\",\"id\":\"%s\",\"title\":\"%s\",\"playlist\":\"%s\",\"lyric\":\"%s\"}",
        seq,error?"false":"true",error?error:"",
        player.remote?"pc":"local",source_name(),(unsigned)is_playing(),current_volume(),player.volume,
        song?player.index+1:0,lib.songs,song?k+1:0,lib.lists,(unsigned)position(),
        (unsigned)(player.remote?player.pcDuration:player.duration), (unsigned)remaining(),
        player.led,player.repeat,(unsigned)!ON(GPIOD,6),hw.codec,hw.lcd,hw.dma,hw.underruns,
        player.remote?player.pcMeter:audio_level(),hw.rxDropped+hw.txDropped,lib.cues,read_keys(),
        player.failure?player.failure:"",song?song->id:"",title,list,lyric);
    if(n>0 && (unsigned)n<sizeof(reply))print_line(reply);
}

static int number(const char *s)
{
    if(!s || *s<'0' || *s>'9') return -1;
    char *end=NULL;
    unsigned long n=strtoul(s,&end,10);
    return *end || n>INT_MAX?-1:(int)n;
}

void poll_serial(void)
{
    static char line[384];
    static uint32_t announce;
    if(!player.connected && now()-announce>=850){
        print_line("LXB1 QtMusic.Lingxi 1");
        announce=now();
    }
    if(!read_line(line,sizeof(line)) || strncmp(line,"LX ",3))return;
    char *ctx=NULL;
    int seq=number(strtok_r(line+3," ",&ctx));
    char *cmd=strtok_r(NULL," ",&ctx);
    if(seq<0 || !cmd)return;
    char *arg=strtok_r(NULL," ",&ctx);
    int n=number(arg);
    if(seq==0){
        if(!strcmp(cmd,"BYE")) {player.connected=false;player_remote(false);}
        else if(!strcmp(cmd,"VU") && n>=0 && n<=100 && player.connected){
            player.pcMeter=n;player.pcLevelAt=now();
        } else if(!strcmp(cmd,"SYNC") && (n==0||n==1)){
            int v=number(strtok_r(NULL," ",&ctx));
            int pos=number(strtok_r(NULL," ",&ctx));
            int dur=number(strtok_r(NULL," ",&ctx));
            if(v<0 || v>100 || pos<0 || dur<0)return;
            player.connected=true;player.heartbeat=now();
            player.pcPlaying=n;player.pcVolume=v;
            player.pcPosition=pos;player.pcDuration=dur;
            if(!ctx)ctx="";
            unsigned len=strlen(ctx);
            if(len>=sizeof(player.pcTitle)){
                len=sizeof(player.pcTitle)-1;
                while(len && ((unsigned char)ctx[len]&0xc0)==0x80)--len;
            }
            memcpy(player.pcTitle,ctx,len);player.pcTitle[len]=0;
        }
        return;
    }
    const char *error=NULL;
    if(!strcmp(cmd,"ITEM")){
        if(n<1 || (unsigned)n>lib.songs){protocol_status(seq,"range");return;}
        Song *s=&lib.data->tracks[n-1];
        char title[152],name[90],b[550];
        quote(title,sizeof(title),s->title);
        quote(name,sizeof(name),lib.data->lists[s->list].title);
        snprintf(b,sizeof(b),"{\"device\":\"LX1\",\"seq\":%d,\"ok\":true,\"track\":%d,\"title\":\"%s\",\"id\":\"%s\",\"list\":%u,\"playlist\":\"%s\"}",
                 seq,n,title,s->id,s->list+1,name);
        print_line(b);return;
    }
    if(!strcmp(cmd,"HANDOFF")){
        int ms=number(strtok_r(NULL," ",&ctx));
        int vol=number(strtok_r(NULL," ",&ctx));
        error=player_action(cmd,ms,arg,vol);
    }else if(strcmp(cmd,"STATUS")) error=player_action(cmd,n,NULL,0);
    protocol_status(seq,error);
}
