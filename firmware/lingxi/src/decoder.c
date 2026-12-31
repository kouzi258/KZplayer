#include "decoder.h"
#include <limits.h>

static uint8_t byte(Decoder *d)
{
    if(d->pos==d->valid){
        unsigned n=d->remain>sizeof(d->buffer)?sizeof(d->buffer):d->remain;
        if(!n || d->io.read(d->io.context,d->buffer,n)!=n){d->error=true;return 0;}
        d->remain-=n;
        d->pos=0;d->valid=n;
    }
    return d->buffer[d->pos++];
}
static int sample16(Decoder *d)
{
    unsigned a=byte(d);
    return (int16_t)(a|((unsigned)byte(d)<<8));
}
static int unpack(Decoder *d)
{
    static const int16_t scale[]={
      7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,
      34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,
      157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,
      724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,
      3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,
      15289,16818,18500,20350,22385,24623,27086,29794,32767};
    static const int8_t move[]={-1,-1,-1,-1,2,4,6,8};
    if(d->error || d->decoded>=d->file.frames)return 0;
    d->decoded++;
    if(d->file.format==1){
        int a=sample16(d);
        return d->file.channels==1?a:(a+sample16(d))/2;
    }
    if(!d->block) {
        d->predictor=sample16(d);
        d->step=byte(d);
        (void)byte(d);
        if(d->step>88){d->error=true;return 0;}
        d->block=1;
        return d->predictor;
    }
    if(d->block&1)d->pair=byte(d);
    unsigned code=d->block&1 ? d->pair&15 : d->pair>>4;
    if(++d->block==d->file.frames_per_block)d->block=0;
    int delta=scale[d->step]*(2*(code&7)+1)/8;
    d->predictor+=code&8?-delta:delta;
    if(d->predictor>32767)d->predictor=32767;
    if(d->predictor<-32768)d->predictor=-32768;
    d->step+=move[code&7];
    if(d->step<0)d->step=0;
    if(d->step>88)d->step=88;
    return d->predictor;
}

uint32_t decoder_duration(const Decoder *d)
{
    return d->file.sample_rate?(uint64_t)d->file.frames*1000/d->file.sample_rate:0;
}
uint32_t decoder_ms(const Decoder *d,unsigned pending)
{
    if(!d->rate || !d->file.sample_rate)return 0;
    uint32_t n=d->played>pending?d->played-pending:0;
    return (uint64_t)d->offset*1000/d->file.sample_rate + (uint64_t)n*1000/d->rate;
}
bool decoder_seek(Decoder *d,uint32_t ms)
{
    const WavFile *f=&d->file;
    if(!f->frames || !d->rate || !f->frames_per_block || ms>=decoder_duration(d)) return false;
    uint32_t pos=wav_seek_offset(f,ms);
    if(d->io.seek(d->io.context,pos)) return false;
    d->played=d->phase=d->block=d->pos=d->valid=0;
    d->error=false;
    d->remain=f->data_bytes-(pos-f->data_offset);
    d->decoded=((pos-f->data_offset)/f->bytes_per_frame)*f->frames_per_block;
    d->offset=(uint64_t)ms*f->sample_rate/1000;
    while(d->decoded<d->offset && !d->error)(void)unpack(d);
    d->first=unpack(d);d->next=unpack(d);
    return !d->error;
}
unsigned decoder_fill(Decoder *d,int16_t *dst,unsigned frames,unsigned volume)
{
    if(d->error || !d->rate || !d->file.sample_rate || d->offset>=d->file.frames)return 0;
    const uint64_t end=(uint64_t)(d->file.frames-d->offset)*d->rate;
    uint64_t at=(uint64_t)d->played*d->file.sample_rate;
    unsigned i=0;
    for(;i<frames && at<end && !d->error;i++){
        int sample=d->first+((d->next-d->first)*(int32_t)(d->phase>>1))/(int32_t)(d->rate>>1);
        dst[i]=(int16_t)((sample*(int)volume)/110);
        d->phase+=d->file.sample_rate;
        while(d->phase>=d->rate && !d->error){
            d->phase-=d->rate;
            d->first=d->next;
            d->next=unpack(d);
        }
        at+=d->file.sample_rate;
    }
    d->played+=i;
    return i;
}
