#include "driver/spi_master.h"
#include "esp_rom_sys.h"
static spi_device_handle_t dev;
static int part,rev,attempts,khz=433920,bw=464,rate=5000,fsk;
static bool ready,ioerr;
static void delayms(int n){vTaskDelay(pdMS_TO_TICKS(n)+1);}
static int reg(int addr,int value){
    uint8_t buf[2]={addr,value},rx[2]={0};
    spi_transaction_t t={.length=value<0?8:16,.tx_buffer=buf,.rx_buffer=rx};
    gpio_set_level(CSN,0);
    int i=1000;
    while(gpio_get_level(MISO)&&i){esp_rom_delay_us(1);i--;}
    if(!i||spi_device_polling_transmit(dev,&t)!=ESP_OK) ioerr=true;
    gpio_set_level(CSN,1);
    return rx[1];
}
static int readreg(int a){return reg(a|(a>=0x30?0xc0:0x80),0);}
static bool radio_init(void){
    gpio_reset_pin(SCK);gpio_reset_pin(MOSI);gpio_reset_pin(MISO);gpio_reset_pin(CSN);
    gpio_set_direction(CSN,GPIO_MODE_OUTPUT);
    gpio_set_level(CSN,1);
    spi_bus_config_t bus={.sclk_io_num=SCK,.mosi_io_num=MOSI,.miso_io_num=MISO,.quadwp_io_num=-1,.quadhd_io_num=-1};
    spi_device_interface_config_t cfg={.clock_speed_hz=1000000,.spics_io_num=-1,.queue_size=1};
    if(spi_bus_initialize(SPI2_HOST,&bus,SPI_DMA_DISABLED)!=ESP_OK ||
       spi_bus_add_device(SPI2_HOST,&cfg,&dev)!=ESP_OK) return false;
    gpio_set_pull_mode(MISO,GPIO_PULLUP_ONLY);
    return true;
}
static unsigned bandwidth_bits(void) {
    switch (bw) {
        case 203: return 0x80;
        case 325: return 0x50;
        case 650: return 0x10;
        default: return 0x30;
    }
}
static void rate_registers(unsigned *exponent, unsigned *mantissa) {
    unsigned best = UINT32_MAX;
    for (unsigned e = 0; e < 16; e++) {
        uint64_t scale = UINT64_C(26000000) << e;
        uint64_t total = ((UINT64_C(1)<<28)*rate + scale/2)/scale;
        if (total < 256 || total > 511) continue;
        unsigned actual = (scale*total + (UINT64_C(1)<<27)) >> 28;
        unsigned error = abs((int)actual-rate);
        if (error < best) {
            *exponent = e;
            *mantissa = total-256;
            best = error;
        }
    }
}
static bool tune(void){
    if(!dev)return false;
    for(attempts=1;attempts<=3;attempts++){
        ioerr=false;
        delayms(20);
        gpio_set_level(CSN,0);esp_rom_delay_us(12);
        gpio_set_level(CSN,1);esp_rom_delay_us(50);
        reg(0x30,-1);delayms(2);
        part=readreg(0x30);rev=readreg(0x31);
        if(ioerr||part!=0||!rev||rev==255||rev!=readreg(0x31))continue;
        reg(0x0a,0x55);if(readreg(0x0a)!=0x55)continue;
        reg(0x0a,0);if(readreg(0x0a)!=0)continue;
        unsigned freq=((uint64_t)khz*65536+13000)/26000;
        unsigned exponent = 7, mantissa = 147;
        rate_registers(&exponent,&mantissa);
        // Route asynchronous data to GDO2. Leave GDO0 high impedance.
        int config[][2]={{0,13},{2,0x2e},{8,0x32},{11,6},{13,freq>>16},
          {14,(freq>>8)&255},{15,freq&255},{16,bandwidth_bits()|exponent},
          {17,mantissa},{18,fsk?0:0x30},{21,0x34},{24,0x18},{25,0x16},
          {27,0x43},{28,0x40},{29,0x91},{33,0x56},{34,0x10}};
        for(unsigned i=0;i<sizeof config/sizeof *config;i++){
            reg(config[i][0],config[i][1]);
            if(readreg(config[i][0])!=config[i][1])ioerr=true;
        }
        if(ioerr)continue;
        reg(0x34,-1);delayms(10);
        if((readreg(0x35)&31)==13&&!ioerr)return true;
    }
    attempts=3;return false;
}
