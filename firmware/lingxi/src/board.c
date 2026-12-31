#include "board.h"

struct hardware hw;

/* No POSIX streams on this target. All serial output uses the bounded TX FIFO. */
int _write(int fd,const void *buf,size_t n) {return -1;}
int _close(int fd) {return -1;}
int _read(int fd,void *buf,size_t n) {return -1;}
int _lseek(int fd,int offset,int whence) {return -1;}
static I2C_HandleTypeDef bus;
static SD_HandleTypeDef sd;
static volatile uint16_t in_put, in_get, out_put, out_get;
static uint8_t input[512], output[2048];
static volatile int wheel;
static volatile bool ready;
static void must(HAL_StatusTypeDef r) { if (r!=HAL_OK) {for (;;) __WFI();} }

void SysTick_Handler(void)
{
    HAL_IncTick();
    if (!ready) return;
    /* Only count completed detents. Reversed transitions cancel contact bounce. */
    static const int8_t change[] = {0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};
    static uint8_t previous,started;
    static int delta;
    unsigned pins = GPIOA->IDR & 3;
    if(!started){started=1;previous=pins;return;}
    if((previous^pins)==3)delta=0;
    else delta += change[previous*4+pins];
    previous = pins;
    if (delta>=4) { ++wheel; delta=0; }
    if (delta<=-4) { --wheel; delta=0; }
}

int read_encoder(void)
{
    __disable_irq();
    int d=wheel;
    wheel=0;
    __enable_irq();
    return d;
}

uint8_t read_keys(void)
{
    return (!ON(GPIOG,10)) | ((!ON(GPIOG,6))<<1) | ((!ON(GPIOG,8))<<2) |
           ((!ON(GPIOG,7))<<3) | ((!ON(GPIOC,5))<<4);
}

void indicators(bool remote,bool playing,bool card,bool error)
{
    unsigned on=(remote<<8)|(playing<<9)|(card<<10)|(error<<11);
    GPIOF->BSRR=(0xf00u & ~on) | (on<<16);
}

void USART1_IRQHandler(void)
{
    uint32_t sr=USART1->SR;
    if (sr & (USART_SR_RXNE|USART_SR_ORE|USART_SR_FE|USART_SR_NE)) {
        uint8_t b=(uint8_t)USART1->DR;
        uint16_t n=(in_put+1u)&(ARRAY_SIZE(input)-1u);
        if (n==in_get || (sr & (USART_SR_ORE|USART_SR_FE|USART_SR_NE))) hw.rxDropped++;
        else {input[in_put]=b; in_put=n;}
    }
    if ((sr & USART_SR_TXE) && (USART1->CR1 & USART_CR1_TXEIE)) {
        if (out_get==out_put) USART1->CR1 &= ~USART_CR1_TXEIE;
        else {USART1->DR=output[out_get];out_get=(out_get+1u)&(ARRAY_SIZE(output)-1u);}
    }
}

void print_line(const char *s)
{
    const size_t mask=ARRAY_SIZE(output)-1;
    if (((out_get-out_put-1)&mask)<strlen(s)+1) {hw.txDropped++;return;}
    unsigned p=out_put;
    while (*s) {output[p]=*s++;p=(p+1)&mask;}
    output[p]='\n';
    __DMB();out_put=(p+1)&mask;
    USART1->CR1 |= USART_CR1_TXEIE;
}

bool read_line(char *s, size_t size)
{
    static size_t used;
    static bool discard;
    static unsigned lastDrops;
    if (lastDrops!=hw.rxDropped) {lastDrops=hw.rxDropped;discard=true;}
    while (in_get!=in_put) {
        uint8_t b=input[in_get]; in_get=(in_get+1u)&(ARRAY_SIZE(input)-1u);
        if (b=='\r') continue;
        if (b=='\n') {
            bool ok=used && !discard;
            s[used]=0;used=0;discard=false;
            if(ok)return true;
        } else if (b<32 || used+1>=size) discard=true;
        else if(!discard) s[used++]=(char)b;
    }
    return false;
}

static void pins(GPIO_TypeDef *p, unsigned bits, unsigned mode, unsigned pull)
{
    GPIO_InitTypeDef g={.Pin=bits,.Mode=mode,.Pull=pull,.Speed=GPIO_SPEED_FREQ_HIGH};
    HAL_GPIO_Init(p,&g);
}

static uint8_t spi_byte(uint8_t b)
{
    while (!(SPI1->SR&SPI_SR_TXE)) {}
    *(__IO uint8_t *)&SPI1->DR=b;
    while (!(SPI1->SR&SPI_SR_RXNE)) {}
    return *(__IO uint8_t *)&SPI1->DR;
}

void nor_read(uint32_t addr,uint8_t *data,unsigned length)
{
    OUT_LOW(GPIOE,6);
    spi_byte(3);spi_byte(addr>>16);spi_byte(addr>>8);spi_byte(addr);
    while (length--) *data++=spi_byte(0xff);
    OUT_HIGH(GPIOE,6);
}

#ifdef LX_FACTORY
/* Diagnostic image only. Never erase a sector. Until the host has provided
   a verified backup and staged one chunk in SRAM there is nothing to write. */
static uint32_t crc32(const uint8_t *ptr,unsigned len)
{
    uint32_t v=0xffffffff;
    while(len--){
        v^=*ptr++;
        for(unsigned bit=0;bit<8;bit++) v=(v>>1)^((0u-(v&1u))&0xedb88320u);
    }
    return ~v;
}
bool write_blank(unsigned addr,unsigned len,unsigned crc)
{
    if(hw.nor!=0xef4017 || hw.ram!=1024 || addr<65536 || addr>=0x800000 ||
       (addr&255) || !len || (len&255) || len>524288 || len>0x800000-addr) return false;
    uint8_t *d=EXT_RAM, *check=EXT_RAM+524288;
    if(crc32(d,len)!=crc) return false;
    nor_read(addr,check,len);
    for(unsigned i=0;i<len;i+=256){
        if(!memcmp(check+i,d+i,256)) continue;
        for(unsigned j=0;j<256;j++) if(check[i+j]!=0xff) return false;
    }
    for(unsigned i=0;i<len;i+=256) {
        if(!memcmp(check+i,d+i,256)) continue;
        unsigned a=addr+i;
        OUT_LOW(GPIOE,6);spi_byte(6);OUT_HIGH(GPIOE,6);
        OUT_LOW(GPIOE,6);spi_byte(2);spi_byte(a>>16);spi_byte(a>>8);spi_byte(a);
        for(unsigned j=0;j<256;j++)spi_byte(d[i+j]);
        OUT_HIGH(GPIOE,6);
        uint32_t ts=now();
        OUT_LOW(GPIOE,6);spi_byte(5);
        while (spi_byte(0xff)&1u) {
            if (now()-ts>30){OUT_HIGH(GPIOE,6);return false;}
        }
        OUT_HIGH(GPIOE,6);
    }
    nor_read(addr,check,len);
    return !memcmp(check,d,len) && crc32(check,len)==crc;
}
#endif

static void spi_init(void)
{
    /* PE4 and PC4 are other devices' selects on the very same SPI bus. */
    GPIOE->BSRR=PIN(4)|PIN(6);
    OUT_HIGH(GPIOC,4);
    pins(GPIOE,PIN(4)|PIN(6),GPIO_MODE_OUTPUT_PP,0);
    pins(GPIOC,PIN(4),GPIO_MODE_OUTPUT_PP,0);
    pins(GPIOA,PIN(5)|PIN(7),GPIO_MODE_AF_PP,0);
    pins(GPIOA,PIN(6),GPIO_MODE_INPUT,GPIO_PULLUP);
    __HAL_RCC_SPI1_CLK_ENABLE();
    SPI1->CR1=SPI_CR1_SSM|SPI_CR1_SSI|SPI_CR1_MSTR|SPI_CR1_BR_1|SPI_CR1_SPE;
    HAL_Delay(1);
    OUT_LOW(GPIOE,6);
    spi_byte(0x9f);
    for (unsigned i=0;i<3;i++) hw.nor=(hw.nor<<8)|spi_byte(0xff);
    OUT_HIGH(GPIOE,6);
}

static unsigned lcd_read(unsigned cmd,int n)
{
    LCD_CMD=cmd;
    unsigned r=0;
    for(int i=0;i<n;i++) r=(r<<8)|(LCD_DATA&255);
    return r;
}

static void fsmc_init(void)
{
    /* NE1 asynchronous RAM, NE2 LCD data/command on address line 19. */
    __HAL_RCC_FSMC_CLK_ENABLE();
    pins(GPIOD,0xffb3,GPIO_MODE_AF_PP,0);
    pins(GPIOE,0xff8b,GPIO_MODE_AF_PP,0);
    pins(GPIOF,0xf03f,GPIO_MODE_AF_PP,0);
    pins(GPIOG,0x023f,GPIO_MODE_AF_PP,0);
    FSMC_Bank1->BTCR[0]=0x1010;
    FSMC_Bank1->BTCR[1]=(6u<<8)|2;
    FSMC_Bank1->BTCR[0]|=1;
    FSMC_Bank1->BTCR[2]=0x1010;
    FSMC_Bank1->BTCR[3]=(22u<<8)|5;
    FSMC_Bank1->BTCR[2]|=1;
    volatile uint16_t *ram=(volatile uint16_t *)EXT_RAM;
    /* Board SRAM is volatile. Check both ends and aliasing before using it. */
    ram[0]=0x52da;ram[524287]=0xc533;
    if (ram[0]==0x52da && ram[524287]==0xc533) hw.ram=1024;
    OUT_LOW(GPIOB,6);OUT_LOW(GPIOB,8);
    pins(GPIOB,PIN(6)|PIN(8),GPIO_MODE_OUTPUT_PP,0);
    HAL_Delay(20);OUT_HIGH(GPIOB,6);HAL_Delay(145);
    hw.lcdD3=lcd_read(0xd3,4);
    hw.lcd04=lcd_read(4,4);
    hw.lcd=hw.lcdD3&0xffff;
    if (hw.lcd==0 || hw.lcd==0xffff) hw.lcd=hw.lcd04&0xffff;
}

int codec_read(uint8_t reg)
{
    uint8_t data=0;
    return HAL_I2C_Mem_Read(&bus,0x30,reg,1,&data,1,15)==HAL_OK ? data : -1;
}

bool codec_write(uint8_t reg,uint8_t value)
{
    return HAL_I2C_Mem_Write(&bus,0x30,reg,1,&value,1,15)==HAL_OK;
}

static void rgb_init(void)
{
    /* H1 3-4. TIM3 at 72 MHz, CH3 on PB0, update requests use DMA1 channel 3. */
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    pins(GPIOB,PIN(0),GPIO_MODE_AF_PP,0);
    TIM3->ARR=89; TIM3->CCR3=0;
    TIM3->CCMR2=(6u<<4)|TIM_CCMR2_OC3PE;
    TIM3->CCER=TIM_CCER_CC3E;
    TIM3->EGR=TIM_EGR_UG;
    TIM3->DIER=TIM_DIER_UDE;
    TIM3->CR1=TIM_CR1_CEN;
}

void rgb(uint8_t energy,uint8_t style,uint8_t volume)
{
    static uint16_t duty[9*24+2];
    if (DMA1_Channel3->CNDTR) return;
    unsigned pos=0;
    for(unsigned i=0;i<9;i++){
        unsigned e=volume<=100?volume:energy;
        int value=(int)(e*9)-(int)i*100;
        unsigned level=value<=0?0:value>=100?24:(unsigned)value*24/100;
        unsigned red=level*(3+i)/11, green=level*(10-i)/10,blue=level*(8-i)/8;
        if(style==2) { red=8;green=3;blue=1; }
        if(!style) red=green=blue=0;
        unsigned grb=(green<<16)|(red<<8)|blue;
        for (unsigned b=0x800000;b;b>>=1) duty[pos++]=(grb&b)?58:25;
    }
    DMA1_Channel3->CCR=0;
    DMA1->IFCR=DMA_IFCR_CGIF3;
    DMA1_Channel3->CPAR=(uint32_t)&TIM3->CCR3;
    DMA1_Channel3->CMAR=(uint32_t)duty;
    DMA1_Channel3->CNDTR=ARRAY_SIZE(duty);
    DMA1_Channel3->CCR=DMA_CCR_DIR|DMA_CCR_MINC|DMA_CCR_MSIZE_0|DMA_CCR_PSIZE_0|DMA_CCR_EN;
}

void HAL_SD_MspInit(SD_HandleTypeDef *h)
{
    __HAL_RCC_SDIO_CLK_ENABLE();
    pins(GPIOC,0x1f00,GPIO_MODE_AF_PP,0);pins(GPIOD,PIN(2),GPIO_MODE_AF_PP,0);
}

bool card_init(void)
{
    hw.card=0;
    if (ON(GPIOD,6)) return false;
    if (sd.Instance==SDIO) HAL_SD_DeInit(&sd);
    memset(&sd,0,sizeof(sd));
    sd.Instance=SDIO;
    sd.Init.ClockDiv=6;
    sd.Init.BusWide=SDIO_BUS_WIDE_1B;
    if (HAL_SD_Init(&sd)!=HAL_OK) return false;
    hw.card=sd.SdCard.LogBlockNbr;
    return hw.card!=0;
}

bool card_read(uint8_t *data,uint32_t sector,unsigned count)
{
    if (!hw.card || ON(GPIOD,6) || sector>=hw.card || count>hw.card-sector) return false;
    if (HAL_SD_ReadBlocks(&sd,data,sector,count,150)!=HAL_OK) return false;
    uint32_t t=now();
    while(HAL_SD_GetCardState(&sd)!=HAL_SD_CARD_TRANSFER) if (now()-t>80) return false;
    return true;
}

/* DR11..DR42 are independent of RTC timekeeping. Only our own marked slots are used. */
uint16_t backup_get(unsigned i) {return *(__IO uint16_t *)((uintptr_t)&BKP->DR11+4*i);}
void backup_put(unsigned i,uint16_t value) {*(__IO uint16_t *)((uintptr_t)&BKP->DR11+4*i)=value;}

void board_init(void)
{
    HAL_Init();
    RCC_OscInitTypeDef osc={.OscillatorType=RCC_OSCILLATORTYPE_HSE,.HSEState=RCC_HSE_ON,
        .HSEPredivValue=RCC_HSE_PREDIV_DIV1,.PLL={.PLLState=RCC_PLL_ON,.PLLSource=RCC_PLLSOURCE_HSE,.PLLMUL=RCC_PLL_MUL9}};
    must(HAL_RCC_OscConfig(&osc));
    RCC_ClkInitTypeDef clk={.ClockType=RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2,
        .SYSCLKSource=RCC_SYSCLKSOURCE_PLLCLK,.AHBCLKDivider=RCC_SYSCLK_DIV1,
        .APB1CLKDivider=RCC_HCLK_DIV2,.APB2CLKDivider=RCC_HCLK_DIV1};
    must(HAL_RCC_ClockConfig(&clk,FLASH_LATENCY_2));
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE(); __HAL_RCC_GPIOE_CLK_ENABLE(); __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE(); __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_AFIO_REMAP_SWJ_NOJTAG();
    __HAL_RCC_PWR_CLK_ENABLE();__HAL_RCC_BKP_CLK_ENABLE();HAL_PWR_EnableBkUpAccess();
    OUT_LOW(GPIOB,4);pins(GPIOB,PIN(4),GPIO_MODE_OUTPUT_PP,0);
    pins(GPIOA,PIN(0)|PIN(1),GPIO_MODE_INPUT,GPIO_PULLUP);
    pins(GPIOC,PIN(5),GPIO_MODE_INPUT,GPIO_PULLUP);
    pins(GPIOD,PIN(6),GPIO_MODE_INPUT,GPIO_PULLUP);
    pins(GPIOG,0x5c0,GPIO_MODE_INPUT,GPIO_PULLUP);
    GPIOF->BSRR=0xf00;pins(GPIOF,0xf00,GPIO_MODE_OUTPUT_PP,0);
    pins(GPIOA,PIN(9),GPIO_MODE_AF_PP,0);pins(GPIOA,PIN(10),GPIO_MODE_INPUT,GPIO_PULLUP);
    __HAL_RCC_USART1_CLK_ENABLE();
    USART1->BRR=625;
    USART1->CR1=USART_CR1_UE|USART_CR1_TE|USART_CR1_RE|USART_CR1_RXNEIE;
    /* F1 has no RX FIFO. Let the UART preempt the 1024-frame DMA copy. */
    HAL_NVIC_SetPriority(USART1_IRQn,0,0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    pins(GPIOB,PIN(10)|PIN(11),GPIO_MODE_AF_OD,0);
    __HAL_RCC_I2C2_CLK_ENABLE();
    bus.Instance=I2C2;bus.Init.ClockSpeed=100000;bus.Init.AddressingMode=I2C_ADDRESSINGMODE_7BIT;
    must(HAL_I2C_Init(&bus));
    spi_init();fsmc_init();rgb_init();
    ready=true;
}
