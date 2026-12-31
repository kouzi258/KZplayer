#include "library.h"
#include "diskio.h"
#include <stdlib.h>
#include <limits.h>

_Static_assert(sizeof(Records)<=1024*1024, "External SRAM too small");
extern const uint8_t disk_start[],disk_end[];
Library lib;
static FATFS fs;
static FIL stream;
static bool opened;
static int loadedList=-1;
static TCHAR work[MAX_PATH_UNITS];
static TCHAR longName[256];
static unsigned limit;
static uint8_t bounce[512] __attribute__((aligned(4)));
static unsigned norm(unsigned x){return x>='a'&&x<='z'?x-32:x;}
static bool same(const TCHAR *a,const TCHAR *b)
{
    while(*a && norm(*a)==norm(*b)){++a;++b;}
    return *a==0 && *b==0;
}

DSTATUS disk_initialize(BYTE d) {return d || !limit ? STA_NOINIT : 0;}
DSTATUS disk_status(BYTE d) {return disk_initialize(d);}
DRESULT disk_read(BYTE d, BYTE *buf, DWORD sector, UINT count)
{
    if(d || sector>=limit || !count || count>limit-sector) return RES_PARERR;
    if(lib.source==SRC_DEMO) memcpy(buf,disk_start+sector*512,count*512u);
    else if(lib.source==SRC_NOR) nor_read(65536+sector*512,buf,count*512u);
    else {
        /* The F1 HAL accesses the SDIO FIFO by words. Avoid unaligned writes. */
        while(count){
            bool aligned=(((uintptr_t)buf&3)==0);
            unsigned n=(!aligned || count<2)?1:(count>8?8:count);
            if(!card_read(aligned?buf:bounce,sector,n)) {lib.ioError=true;return RES_ERROR;}
            if(!aligned)memcpy(buf,bounce,512);
            buf+=n*512;sector+=n;count-=n;
        }
    }
    return RES_OK;
}
DRESULT disk_write(BYTE d,const BYTE *buf,DWORD sector,UINT count){return RES_WRPRT;}
DRESULT disk_ioctl(BYTE d,BYTE cmd,void *p)
{
    if(d)return RES_PARERR;
    if(cmd==GET_SECTOR_COUNT) *(DWORD *)p=limit;
    else if(cmd==GET_SECTOR_SIZE) *(WORD *)p=512;
    else if(cmd!=CTRL_SYNC) return RES_PARERR;
    return RES_OK;
}

static size_t ulen(const TCHAR *text){size_t n=0;while(text[n])++n;return n;}
static bool join(TCHAR *out,unsigned cap,const TCHAR *base,const TCHAR *name)
{
    unsigned n=ulen(base),m=ulen(name);
    if(n+m+2>cap) return false;
    if(out!=base)memcpy(out,base,n*sizeof(TCHAR));
    if(n && out[n-1]!='/')out[n++]='/';
    memcpy(out+n,name,(m+1)*sizeof(TCHAR));
    return true;
}
static void utf8(char *out,unsigned cap,const TCHAR *name,unsigned n)
{
    unsigned pos=0;
    for(unsigned k=0;k<n && name[k] && pos+4<cap;k++){
        unsigned c=name[k];
        if(c>=0xd800 && c<=0xdfff)c='?';
        if(c<128)out[pos++]=c;
        else {
            if(c<2048) out[pos++]=0xc0|(c>>6);
            else {out[pos++]=0xe0|(c>>12);out[pos++]=0x80|((c>>6)&63);}
            out[pos++]=0x80|(c&63);
        }
    }
    out[pos]=0;
}
static void copy_text(char *out,unsigned cap,const char *src)
{
    unsigned n=0;
    for(;*src && n+1<cap;src++) if((uint8_t)*src>=32)out[n++]=*src;
    if(*src)while(n && ((unsigned char)*src&0xc0)==0x80) {n--;src--;}
    out[n]=0;
}

static unsigned load(const TCHAR *folder,const TCHAR *name,void *dst,unsigned bytes)
{
    if(!join(work,MAX_PATH_UNITS,folder,name))return 0;
    FIL f;
    UINT n=0;
    if(f_open(&f,work,FA_READ)!=FR_OK)return 0;
    if(f_size(&f)>bytes || f_read(&f,dst,f_size(&f),&n)!=FR_OK) n=0;
    f_close(&f);
    return n;
}

static bool isWav(const TCHAR *name)
{
    unsigned len=ulen(name);
    return len>4 && len<MAX_FILE && same(name+len-4,u".WAV");
}
static void scan(const TCHAR *folder,const TCHAR *base)
{
    if(lib.lists>=MAX_LISTS || lib.songs>=MAX_TRACKS || ulen(folder)>=MAX_FILE)return;
    Playlist *list=&lib.data->lists[lib.lists];
    memset(list,0,sizeof(*list));
    memcpy(list->folder,folder,(ulen(folder)+1)*2);
    list->first=lib.songs;
    utf8(list->title,sizeof(list->title),base,ulen(base));
    DIR dir;
    if(f_opendir(&dir,folder)!=FR_OK)return;
    FILINFO info={.lfname=longName,.lfsize=ARRAY_SIZE(longName)};
    while(lib.songs<MAX_TRACKS && f_readdir(&dir,&info)==FR_OK && info.fname[0]){
        if(info.fattrib&(AM_DIR|AM_HID|AM_SYS)) continue;
        const TCHAR *name=info.lfname[0]?info.lfname:info.fname;
        if(!isWav(name))continue;
        Song *song=&lib.data->tracks[lib.songs++];
        memset(song,0,sizeof(*song));
        memcpy(song->file,name,(ulen(name)+1)*2);
        song->list=lib.lists;
        utf8(song->title,sizeof(song->title),name,ulen(name)-4);
        list->count++;
    }
    f_closedir(&dir);
    if(!list->count)return;
    ++lib.lists;
    char *txt=lib.data->lyrics;
    unsigned n=load(folder,u"NAME.TXT",txt,63);
    if(n){txt[n]=0;copy_text(list->title,sizeof(list->title),txt);}
    n=load(folder,u"INDEX.TXT",txt,65535);
    txt[n]=0;
    /* An index may label existing files, never name an arbitrary path. */
    char *line=txt;
    while(*line){
        char *end=strchr(line,'\n');
        if(end)*end=0;
        char *first=strchr(line,'\t');
        char *second=first?strchr(first+1,'\t'):NULL;
        if(first && second && first-line<=12){
            *first++=0;*second++=0;
            TCHAR field[13]={0};
            for(unsigned k=0;line[k];k++)field[k]=(uint8_t)line[k];
            for(unsigned j=list->first;j<lib.songs;j++){
                Song *s=&lib.data->tracks[j];
                if(!same(s->file,field))continue;
                if(strlen(first)==64 && strspn(first,"0123456789abcdef")==64)memcpy(s->id,first,65);
                if(*second)copy_text(s->title,sizeof(s->title),second);
                break;
            }
        }
        if(!end)break;
        line=end+1;
    }
}

void library_close(void)
{
    if(opened){f_close(&stream);opened=false;}
}
bool library_mount(enum Source src)
{
    library_close();
    f_mount(NULL,u"0:",0);
    memset(&lib,0,sizeof(lib));
    if(hw.ram!=1024)return false;
    lib.data=(Records *)EXT_RAM;
    loadedList=-1;
    lib.source=src;
    if(src==SRC_TF) {if(!card_init())return false;limit=hw.card;}
    else if(src==SRC_NOR) {if(hw.nor!=0xef4017)return false;limit=0x7f0000/512;}
    else limit=(unsigned)(disk_end-disk_start)/512;
    if(f_mount(&fs,u"0:",1)!=FR_OK)return false;
    scan(u"/",src==SRC_DEMO?u"Demo":u"Root");
    scan(u"/QTMUSIC",u"QtMusic");
    DIR dir;
    if(f_opendir(&dir,u"/QTMUSIC")==FR_OK){
        TCHAR dn[MAX_FILE],lfn[256];
        FILINFO info={.lfname=lfn,.lfsize=ARRAY_SIZE(lfn)};
        while(lib.lists<MAX_LISTS && f_readdir(&dir,&info)==FR_OK && info.fname[0]){
            if(!(info.fattrib&AM_DIR) || (info.fattrib&(AM_SYS|AM_HID)) || info.fname[0]=='.')continue;
            TCHAR *name=lfn[0]?lfn:info.fname;
            if(join(dn,MAX_FILE,u"/QTMUSIC",name))scan(dn,name);
        }
        f_closedir(&dir);
    }
    return lib.songs>0 && !lib.ioError;
}
bool library_auto(void)
{
    return library_mount(SRC_TF) || library_mount(SRC_NOR) || library_mount(SRC_DEMO);
}
const char *source_name(void)
{
    return lib.source==SRC_TF?"tf":lib.source==SRC_NOR?"flash":"demo";
}

static char *stamp(char *s,uint32_t *t)
{
    if(*s!='[' || s[1]<'0' || s[1]>'9')return NULL;
    char *end;
    unsigned long min=strtoul(s+1,&end,10);
    if(*end!=':' || min>999)return NULL;
    s=end+1;
    unsigned long sec=strtoul(s,&end,10);
    if(s==end || sec>=60)return NULL;
    *t=(min*60+sec)*1000;
    if(*end=='.' || *end==':'){
        end++;
        unsigned mult=100;
        while(*end>='0' && *end<='9'){*t+=(*end++-'0')*mult;mult/=10;}
        /* Some legacy QtMusic LRC files append a second, redundant .00. */
        if(!strncmp(end,".00]",4))end+=3;
    }
    return *end==']'?end+1:NULL;
}
static void lyrics(Song *song,Playlist *list)
{
    TCHAR name[MAX_FILE];
    memcpy(name,song->file,sizeof(name));
    memcpy(name+ulen(name)-4,u".LRC",10);
    char *buf=lib.data->lyrics;
    unsigned n=load(list->folder,name,buf,65535);
    buf[n]=0;lib.cues=0;
    if(!n)return;
    char *off=strstr(buf,"[offset:");
    long shift=off?strtol(off+8,NULL,10):0;
    if(shift<-600000 || shift>600000)shift=0;
    char *line=buf;
    if(n>=3 && !memcmp(line,"\xef\xbb\xbf",3))line+=3;
    while(*line && lib.cues<MAX_LYRICS){
        char *end=strchr(line,'\n');
        if(end){*end=0;if(end!=line && end[-1]=='\r')end[-1]=0;}
        uint32_t ms;
        char *after=line,*p;
        while((p=stamp(after,&ms)))after=p;
        while(line<after && lib.cues<MAX_LYRICS){
            p=stamp(line,&ms);
            if(!p)break;
            long adjusted=(long)ms-shift;
            ms=adjusted<0?0u:(uint32_t)adjusted;
            unsigned i=lib.cues++;
            while(i && lib.data->cues[i-1].time>ms) {
                lib.data->cues[i]=lib.data->cues[i-1];--i;
            }
            lib.data->cues[i]=(Cue){ms,(uint16_t)(after-buf)};
            line=p;
        }
        if(!end)break;
        line=end+1;
    }
}
const char *lyric_at(uint32_t ms,int ahead)
{
    unsigned lo=0,hi=lib.cues;
    while(lo<hi){
        unsigned mid=(lo+hi)/2;
        if(lib.data->cues[mid].time<=ms)lo=mid+1;else hi=mid;
    }
    int i=(int)lo-1+ahead;
    return i<0 || (unsigned)i>=lib.cues?"":lib.data->lyrics+lib.data->cues[i].offset;
}

size_t library_read(void *data,size_t bytes)
{
    UINT n=0;
    if(!opened || f_read(&stream,data,bytes,&n)!=FR_OK)lib.ioError=true;
    return n;
}
bool library_seek(uint32_t pos)
{
    return opened && pos<=f_size(&stream) && f_lseek(&stream,pos)==FR_OK && f_tell(&stream)==pos;
}
static size_t read_wav(void *ctx,void *dst,size_t len) {return library_read(dst,len);}
static int seek_wav(void *ctx,uint32_t pos) {return !library_seek(pos);}

bool library_open(unsigned index,WavFile *file)
{
    library_close();
    if(index>=lib.songs)return false;
    Song *s=&lib.data->tracks[index];
    Playlist *list=&lib.data->lists[s->list];
    lib.ioError=false;
    if(loadedList!=s->list){
        lib.fontSize=load(list->folder,u"FONT.BIN",lib.data->font,sizeof(lib.data->font));
        if(lib.fontSize%34)lib.fontSize=0;
        loadedList=s->list;
    }
    lyrics(s,list);
    if(!join(work,MAX_PATH_UNITS,list->folder,s->file) || f_open(&stream,work,FA_READ)!=FR_OK)return false;
    opened=true;
    WavIo io={NULL,read_wav,seek_wav};
    if(!wav_open(&io,file) || file->data_offset>f_size(&stream) ||
        file->data_bytes>f_size(&stream)-file->data_offset ||
        (uint64_t)file->frames*1000/file->sample_rate>INT32_MAX) {
        library_close();
        return false;
    }
    return true;
}

int library_find(const char *id)
{
    if(!id || strlen(id)!=64)return -1;
    for(unsigned i=0;i<lib.songs;++i) if(!strcmp(id,lib.data->tracks[i].id))return (int)i;
    return -1;
}
uint32_t identity(unsigned i)
{
    Song *s=&lib.data->tracks[i];
    uint32_t v=2166136261u;
    const char *a[]={lib.data->lists[s->list].title,s->title,s->id};
    for(unsigned n=0;n<3;n++) for(const uint8_t *p=(const uint8_t *)a[n];*p;p++)v=(v^*p)*16777619u;
    return v;
}
