#include "player.h"

/* ILI9341 on FSMC NE2. The high half of U6 holds an RGB565 shadow of
   the LCD. Only changed strips are sent to the display; no frame clearing. */
#define W 320
#define H 240
#define FB ((uint16_t *)(EXT_RAM+0xb0000))
_Static_assert(sizeof(Records)<=0xb0000,"LCD shadow overlaps index");
#define C(r,g,b) (((r)>>3)<<11 | ((g)>>2)<<5 | ((b)>>3))
enum { BG=C(18,31,42), FG=C(245,244,229), FADE=C(153,180,192),
       PEACH=C(255,166,114), MINT=C(114,218,193), EDGE=C(47,70,83), DISC=C(10,19,32) };
extern const uint8_t font_start[],font_end[];
static bool enabled;
static void cmd(unsigned c,unsigned p){LCD_CMD=c;LCD_DATA=p;}
static void flush(int x,int y,int w,int h)
{
    if(!enabled || w<=0 || h<=0)return;
    LCD_CMD=0x2a;LCD_DATA=x>>8;LCD_DATA=x&255;LCD_DATA=(x+w-1)>>8;LCD_DATA=(x+w-1)&255;
    LCD_CMD=0x2b;LCD_DATA=y>>8;LCD_DATA=y&255;LCD_DATA=(y+h-1)>>8;LCD_DATA=(y+h-1)&255;
    LCD_CMD=0x2c;
    for(int k=y;k<y+h;k++)for(int j=x;j<x+w;j++)LCD_DATA=FB[k*W+j];
}
static void rect(int x,int y,int w,int h,uint16_t c)
{
    for(int k=y;k<y+h;k++)for(int j=x;j<x+w;j++)FB[k*W+j]=c;
}
static unsigned next_char(const char **s)
{
    const uint8_t *a=(const uint8_t *)*s;
    if(!*a)return 0;
    unsigned c=*a++;
    if(c>=128){
        int n=c<192?0:c<224?1:c<240?2:3;
        if(!n)c='?';
        else c&=(1u<<(6-n))-1;
        while(n--){
            if((*a&0xc0)!=0x80){c='?';break;}
            c=(c<<6)|(*a++&63);
        }
    }
    *s=(const char *)a;
    return c;
}
static const uint8_t *glyph(const uint8_t *data,unsigned size,unsigned code)
{
    unsigned a=0,b=size/34;
    while(a<b){
        unsigned mid=(a+b)/2;
        const uint8_t *p=data+mid*34;
        unsigned n=p[0]+256u*p[1];
        if(n==code)return p+2;
        if(n<code)a=mid+1;else b=mid;
    }
    return NULL;
}
static int width(const char *s)
{
    int px=0;
    while(*s && px<2048)px+=next_char(&s)<128?8:16;
    return px;
}
static void text(int x,int y,int right,const char *s,unsigned color,unsigned scale)
{
    while(*s && x<right){
        unsigned code=next_char(&s);
        int w=code<128?8:16;
        const uint8_t *g=glyph(font_start,(unsigned)(font_end-font_start),code);
        if(!g && lib.fontSize)g=glyph(lib.data->font,lib.fontSize,code);
        if(!g)g=glyph(font_start,(unsigned)(font_end-font_start),'?');
        if(!g)return;
        for(unsigned r=0;r<16;r++){
            unsigned bits=g[2*r]+256u*g[2*r+1];
            for(int c=0;c<w;c++){
                int px=x+c*(int)scale;
                if(px>=0 && px+(int)scale<=right && (bits&(0x8000u>>c)))rect(px,y+r*scale,scale,scale,color);
            }
        }
        x+=w*(int)scale;
    }
}
static void record(void)
{
    for(int y=-26;y<=26;y++)for(int x=-26;x<=26;x++){
        int r=x*x+y*y;
        int c=r<9?DISC:r<78?PEACH:r<258?DISC:r<305?EDGE:r<451?DISC:r<495?EDGE:r<682?DISC:BG;
        if(r>90 && r<675 && x<0 && y<0 && (x-y)<5 && (y-x)<8)c=EDGE;
        FB[(65+y)*W+42+x]=c;
    }
}
void screen_init(void)
{
    if(hw.lcd!=0x9341 || hw.ram!=1024)return;
    /* U7 is a 16-bit ILI9341 module. A valid ID and writable display RAM
       do not imply that its panel drive and backlight are enabled. */
    static const struct { uint8_t reg, size, data[5]; } setup[]={
        {0xcf,3,{0x00,0xc1,0x30}},             /* power control B */
        {0xed,4,{0x64,0x03,0x12,0x81}},        /* power-on sequence */
        {0xe8,3,{0x85,0x00,0x78}},             /* driver timing A */
        {0xcb,5,{0x39,0x2c,0x00,0x34,0x02}},  /* power control A */
        {0xf7,1,{0x20}},                       /* pump ratio */
        {0xea,2,{0x00,0x00}},                  /* driver timing B */
        {0xc0,1,{0x23}}, {0xc1,1,{0x10}},
        {0xc5,2,{0x3e,0x28}}, {0xc7,1,{0x86}},
        {0x36,1,{0x28}},                       /* landscape, BGR */
        {0x37,2,{0,0}},                        /* no vertical scroll */
        {0x3a,1,{0x55}},                       /* RGB565 */
        {0xb1,2,{0,0x18}},
        {0xb6,3,{8,0x82,0x27}},
        {0xf2,1,{0}}, {0x26,1,{1}},           /* default gamma curve */
    };
    LCD_CMD=0x28;HAL_Delay(25);
    LCD_CMD=0x01;HAL_Delay(150);
    for(unsigned i=0;i<ARRAY_SIZE(setup);i++){
        LCD_CMD=setup[i].reg;
        for(unsigned j=0;j<setup[i].size;j++)LCD_DATA=setup[i].data[j];
    }
    LCD_CMD=0x13; /* normal display */
    LCD_CMD=0x11;HAL_Delay(155);
    LCD_CMD=0x21; /* INVON: the installed panel otherwise shows complementary colours. */
    cmd(0x53,0x24); /* brightness control and backlight, no dimming */
    cmd(0x51,0xff);
    enabled=true;
    rect(0,0,W,H,BG);
    text(16,10,140,"QtMusic",MINT,1);
    rect(16,33,288,1,EDGE);
    record();
    rect(16,98,288,1,EDGE);
    rect(16,207,288,1,EDGE);
    text(18,216,78,"上一首",FADE,1);
    text(168,216,228,"下一首",FADE,1);
    flush(0,0,W,H);
    screen_render(); /* Draw the first song and controls before enabling PB8. */
    LCD_CMD=0x29;HAL_Delay(50);
    OUT_HIGH(GPIOB,8);
}

static uint32_t hash(const char *s)
{
    uint32_t h=0;
    for(unsigned i=0;s[i] && i<768;i++)h=h*31+(unsigned char)s[i];
    return h;
}
static void strip(unsigned row,int x,int y,int w,const char *s,uint16_t color,bool center)
{
    static uint32_t shown[10],since[10];
    uint32_t h=hash(s)^color;
    int len=width(s),step=0;
    if(shown[row]==h && len<=w)return;
    if(shown[row]!=h){since[row]=now();shown[row]=h;}
    if(len>w){
        int phase=(int)(((now()-since[row])/65)%(unsigned)(len-w+52))-26;
        step=phase<0?0:phase>len-w?len-w:phase;
    }
    rect(x,y,w,16,BG);
    /* A long line slides within its own strip, never across neighbouring labels. */
    int offset=step;
    while(*s && offset>0){
        const char *next=s;
        int advance=next_char(&next)<128?8:16;
        if(advance>offset)break;
        s=next;offset-=advance;
    }
    int start=x+(center && len<w?(w-len)/2:0);
    if(offset>0){
        uint16_t saved[16*16];
        for(int r=0;r<16;r++)memcpy(saved+r*16,FB+(y+r)*W+x-offset,offset*2);
        text(start-offset,y,x+w,s,color,1);
        for(int r=0;r<16;r++)memcpy(FB+(y+r)*W+x-offset,saved+r*16,offset*2);
    }else text(start,y,x+w,s,color,1);
    flush(x,y,w,16);
}

void screen_render(void)
{
    static uint32_t last;
    if(!enabled || now()-last<82)return;
    last=now();
    const bool pc=player.remote;
    const char *src=pc?"PC":lib.source==SRC_TF?"TF":lib.source==SRC_NOR?"FLASH":"DEMO";
    unsigned pos=position(),dur=pc?player.pcDuration:player.duration;
    char b[80];
    if(remaining())snprintf(b,sizeof(b),"%s   %u:%02u   VOL %u",src,(unsigned)remaining()/60,(unsigned)remaining()%60,current_volume());
    else snprintf(b,sizeof(b),"%s    VOL %u",src,current_volume());
    strip(0,110,10,196,b,FADE,false);
    strip(1,82,46,222,pc?player.pcTitle:lib.songs?lib.data->tracks[player.index].title:"NO MEDIA",FG,false);
    if(pc)snprintf(b,sizeof(b),"PC    %s",player.pcPlaying?"PLAYING":"PAUSED");
    else if(lib.songs){
        Playlist *list=&lib.data->lists[lib.data->tracks[player.index].list];
        snprintf(b,sizeof(b),"%02u/%02u  %s  %s",player.index-list->first+1,list->count,
            player.repeat==1?"ONE":player.repeat==2?"MIX":"LOOP",list->title);
    }else b[0]=0;
    strip(2,82,71,222,b,FADE,false);
    const char *line=pc?"电脑联动":lyric_at(pos,0);
    const char *next=pc?"旋钮控制音量":lyric_at(pos,1);
    if(!hw.codec)line="ES8311 OFFLINE";
    else if(player.failure)line=player.failure;
    else if(!*line)line=is_playing()?"播放中":"已暂停";
    strip(3,14,112,292,line,MINT,true);
    strip(4,14,138,292,next,FADE,true);
    unsigned filled=dur?(uint64_t)pos*288/dur:0;
    if(filled>288)filled=288;
    static unsigned old=999;
    if(old!=filled){
        old=filled;
        rect(16,168,288,4,EDGE);rect(16,168,filled,4,PEACH);flush(16,168,288,4);
    }
    snprintf(b,sizeof(b),"%02u:%02u",pos/60000,pos/1000%60);
    strip(5,16,181,72,b,FADE,false);
    strip(6,90,181,140,is_playing()?"PLAYING":"PAUSED",is_playing()?PEACH:FADE,true);
    snprintf(b,sizeof(b),"%02u:%02u",dur/60000,dur/1000%60);
    strip(7,253,181,64,b,FADE,false);
    strip(8,88,216,52,is_playing()?"暂停":"播放",PEACH,true);
    strip(9,243,216,60,pc?"模式":"歌单",FADE,true);
}
