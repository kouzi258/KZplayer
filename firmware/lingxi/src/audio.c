#include "board.h"

/* 72 MHz / (256 * 6) = 46875 Hz. The mixer resamples instead of playing
   a 44.1 kHz source at this clock. The mono amplifier gets both slots. */
enum { HALF=1024 };
static int16_t samples[2][HALF*2] __attribute__((aligned(4)));
/* Producer is the main loop. Only the DMA ISR consumes these slots.
   Six queued blocks allow slow FAT/lyric reads without blocking audio. */
enum { SLOT_COUNT=7 };
typedef struct { int16_t pcm[HALF]; uint16_t count,peak; } Block;
static Block fifo[SLOT_COUNT];
static volatile unsigned get,put,queued,energy;
static volatile uint32_t left[2];
static volatile bool active,priming,draining;
void DMA2_Channel2_IRQHandler(void)
{
    uint32_t flags=DMA2->ISR;
    DMA2->IFCR=DMA_IFCR_CGIF2;
    if (flags&DMA_ISR_TEIF2) {hw.underruns++;return;}
    unsigned done=(flags&DMA_ISR_TCIF2)?1:0;
    if (!(flags&(DMA_ISR_HTIF2|DMA_ISR_TCIF2)))return;
    hw.dma++;
    left[done]=0;
    if(!active)return;
    int16_t *d=samples[done];
    if(priming || get==put){
        if(!priming && !draining) hw.underruns++;
        memset(d,0,sizeof(samples[done]));
        energy=energy*7/8;
        return;
    }
    Block *b=&fifo[get];
    for(unsigned i=0;i<HALF;i++) d[2*i]=d[2*i+1]=b->pcm[i];
    left[done]=b->count;
    queued-=b->count;
    energy=b->peak>energy?b->peak:energy*7/8;
    get=(get+1)%SLOT_COUNT;
}
void audio_service(Mixer mix)
{
    if(!active || !mix || draining || (put+1)%SLOT_COUNT==get)return;
    Block *b=&fifo[put];
    unsigned n=mix(b->pcm,HALF);
    if(n){
        int peak=0;
        for(unsigned i=0;i<n;i++){
            int a=b->pcm[i];if(a<0)a=-a;
            if(a>peak)peak=a;
        }
        if(n<HALF) memset(b->pcm+n,0,(HALF-n)*2);
        b->count=n;
        b->peak=peak>=8000?100u:(unsigned)peak/80;
        __disable_irq();
        queued+=n;__DMB();
        put=(put+1)%SLOT_COUNT;
        __enable_irq();
    }
    if(n<HALF)draining=true;
    if(priming && (queued>=3*HALF || draining))priming=false;
}

uint32_t audio_queued(void)
{
    __disable_irq();
    uint32_t frames=left[0]+left[1]+queued;
    __enable_irq();
    return frames;
}
uint8_t audio_level(void) {return (uint8_t)energy;}

void audio_enable(bool on)
{
    if(!on)OUT_LOW(GPIOB,4);
    if(on && !active){priming=true;draining=false;}
    active=on && hw.codec;
    if(active)OUT_HIGH(GPIOB,4);
}

void audio_clear(void)
{
    audio_enable(false);
    left[0]=left[1]=energy=get=put=queued=0;
    memset(samples,0,sizeof(samples));
}

void audio_init(void)
{
    GPIO_InitTypeDef g={.Pin=PIN(15),.Mode=GPIO_MODE_AF_PP,.Speed=GPIO_SPEED_FREQ_HIGH};
    HAL_GPIO_Init(GPIOA,&g);
    g.Pin=PIN(3)|PIN(5); HAL_GPIO_Init(GPIOB,&g);
    g.Pin=PIN(7); HAL_GPIO_Init(GPIOC,&g);
    __HAL_RCC_SPI3_CLK_ENABLE(); __HAL_RCC_DMA2_CLK_ENABLE();
    SPI3->I2SCFGR=SPI_I2SCFGR_I2SMOD|SPI_I2SCFGR_I2SCFG_1;
    SPI3->I2SPR=SPI_I2SPR_MCKOE|3;
    DMA2_Channel2->CPAR=(uint32_t)&SPI3->DR;
    DMA2_Channel2->CMAR=(uint32_t)samples;
    DMA2_Channel2->CNDTR=HALF*4;
    DMA2_Channel2->CCR=DMA_CCR_DIR|DMA_CCR_MINC|DMA_CCR_MSIZE_0|DMA_CCR_PSIZE_0|
        DMA_CCR_PL_1|DMA_CCR_CIRC|DMA_CCR_HTIE|DMA_CCR_TCIE|DMA_CCR_TEIE|DMA_CCR_EN;
    HAL_NVIC_SetPriority(DMA2_Channel2_IRQn,1,0);
    HAL_NVIC_EnableIRQ(DMA2_Channel2_IRQn);
    SPI3->CR2=SPI_CR2_TXDMAEN;
    SPI3->I2SCFGR|=SPI_I2SCFGR_I2SE;
    /* ES8311 U19 in I2S slave mode. U21 (microphone) remains untouched. */
    if(!codec_write(0,0x1f)) return;
    HAL_Delay(20);
    static const uint8_t setup[][2]={
        {0,0},{0,0x80},{1,0x3f},{2,0},{3,0x10},{4,0x10},{5,0},{6,3},{7,0},{8,0xff},
        {9,0x0c},{0x0a,0x4c},{0x0d,0x01},{0x0e,0x02},{0x12,0},{0x13,0x10},
        {0x31,0},{0x32,0xbf},{0x37,0x08}
    };
    for(unsigned i=0;i<ARRAY_SIZE(setup);i++) if(!codec_write(setup[i][0],setup[i][1])) return;
    if(codec_read(9)==12 && codec_read(0x32)==0xbf && codec_read(0xfd)==0x83 && codec_read(0xfe)==0x11) hw.codec=0x8311;
}
