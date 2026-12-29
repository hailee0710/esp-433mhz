#pragma once
#include "driver/rmt_tx.h"
#include "esp_timer.h"
#include "decode.h"

enum { TX_REPEATS = 6, TX_SYMBOLS = 33 };
static rmt_symbol_word_t tx_symbols[TX_REPEATS * TX_SYMBOLS];
static rmt_symbol_word_t tx_hold_symbols[TX_SYMBOLS];
static int64_t next_tx_us;
static volatile bool tx_hold_active;
static volatile uint16_t tx_hold_btn;
static volatile int64_t tx_hold_end_us;

static bool set_ook_power(void) {
    // PATABLE burst: index 0 is carrier off, index 1 is carrier on.
    uint8_t bytes[] = {0x7e, 0x00, 0x34};
    spi_transaction_t transaction = {.length = sizeof(bytes)*8, .tx_buffer = bytes};
    gpio_set_level(CSN,0);
    int remaining = 1000;
    while (gpio_get_level(MISO) && remaining--) esp_rom_delay_us(1);
    bool ok = remaining >= 0 && spi_device_polling_transmit(dev,&transaction) == ESP_OK;
    gpio_set_level(CSN,1);
    if (!ok) return false;
    reg(0x22,0x11);
    return readreg(0x22)==0x11 && !ioerr;
}

typedef struct {
    rmt_channel_handle_t channel;
    rmt_encoder_handle_t encoder;
    bool enabled;
} TxChannel;

static bool tx_channel_open(TxChannel *tx) {
    if (readreg(0x02)!=0x2e || ioerr) return false;
    rmt_tx_channel_config_t config = {
        .gpio_num=GDO0,.clk_src=RMT_CLK_SRC_DEFAULT,.resolution_hz=1000000,
        .mem_block_symbols=192,.trans_queue_depth=1
    };
    rmt_copy_encoder_config_t encoder_config = {};
    if (rmt_new_tx_channel(&config,&tx->channel)!=ESP_OK ||
        rmt_new_copy_encoder(&encoder_config,&tx->encoder)!=ESP_OK ||
        rmt_enable(tx->channel)!=ESP_OK) return false;
    tx->enabled = true;
    ioerr = false;
    reg(0x36,-1); // SIDLE
    delayms(2);
    if ((readreg(0x35)&31)!=1 || ioerr ||
        readreg(0x02)!=0x2e || !set_ook_power()) return false;
    reg(0x35,-1); // STX
    delayms(3);
    return (readreg(0x35)&31)==0x13 && !ioerr;
}

static void tx_channel_close(TxChannel *tx) {
    reg(0x36,-1);
    if (tx->enabled) rmt_disable(tx->channel);
    if (tx->encoder) rmt_del_encoder(tx->encoder);
    if (tx->channel) rmt_del_channel(tx->channel);
    tx->channel = NULL;
    tx->encoder = NULL;
    tx->enabled = false;
    gpio_set_direction(GDO0,GPIO_MODE_INPUT);
    ready = tune();
}

static bool tx_send(TxChannel *tx, rmt_symbol_word_t *symbols, size_t count, int wait_ms) {
    rmt_transmit_config_t transmit = {};
    return rmt_transmit(tx->channel,tx->encoder,symbols,count*sizeof *symbols,&transmit)==ESP_OK &&
        rmt_tx_wait_all_done(tx->channel,wait_ms)==ESP_OK;
}

static uint32_t tx_airtime(const rmt_symbol_word_t *symbols, size_t count) {
    uint32_t airtime=0;
    for (size_t i=0; i<count; i++) airtime += symbols[i].duration0 + symbols[i].duration1;
    return airtime;
}

static bool emit_symbols(rmt_symbol_word_t *symbols, size_t count) {
    TxChannel tx = {0};
    bool sent = false;
    if (tx_channel_open(&tx))
        sent = tx_send(&tx,symbols,count,(int)(tx_airtime(symbols,count)/1000)+100);
    tx_channel_close(&tx);
    return sent;
}

static bool emit_symbols_hold(rmt_symbol_word_t *symbols, size_t count, uint32_t duration_ms) {
    TxChannel tx = {0};
    bool sent = false;
    if (tx_channel_open(&tx)) {
        sent = true;
        int wait_ms = (int)(tx_airtime(symbols,count)/1000)+100;
        int64_t end = esp_timer_get_time() + (int64_t)duration_ms*1000;
        while (esp_timer_get_time() < end) {
            if (!tx_send(&tx,symbols,count,wait_ms)) {
                sent = false;
                break;
            }
        }
    }
    tx_channel_close(&tx);
    return sent;
}

static rmt_symbol_word_t ook_sync(int unit) {
    return (rmt_symbol_word_t){.level0=1,.duration0=unit,.level1=0,.duration1=31*unit};
}

static int build_raw32_frame(uint32_t code, rmt_symbol_word_t *out) {
    int n=0;
    for (int bit=0; bit<32; bit++) {
        bool one = (code >> (31-bit)) & 1;
        out[n++] = (rmt_symbol_word_t){
            .level0=1,.duration0=one?750:250,.level1=0,.duration1=one?250:750
        };
    }
    out[n++] = (rmt_symbol_word_t){.level0=1,.duration0=250,.level1=0,.duration1=8500};
    return n;
}

static bool emit_raw32(uint32_t code) {
    for (int frame=0; frame<TX_REPEATS; frame++)
        build_raw32_frame(code, tx_symbols + frame*TX_SYMBOLS);
    return emit_symbols(tx_symbols, TX_REPEATS * TX_SYMBOLS);
}

static bool emit_raw32_hold(uint32_t code, uint32_t duration_ms) {
    build_raw32_frame(code, tx_hold_symbols);
    return emit_symbols_hold(tx_hold_symbols, TX_SYMBOLS, duration_ms);
}

static int build_protocol_frame(int protocol,uint32_t code,int unit,rmt_symbol_word_t *out) {
    int n=0;
    if (protocol==EV1527) out[n++]=ook_sync(unit);
    for (int bit=23; bit>=0; bit--) {
        bool one=(code>>bit)&1;
        out[n++]=(rmt_symbol_word_t){
            .level0=1,.duration0=one?3*unit:unit,.level1=0,.duration1=one?unit:3*unit
        };
    }
    if (protocol==PT2262) out[n++]=ook_sync(unit);
    return n;
}

static bool emit_protocol(int protocol,uint32_t code,int unit) {
    if (protocol!=EV1527 && protocol!=PT2262) return false;
    int n=0;
    for (int frame=0; frame<TX_REPEATS; frame++)
        n += build_protocol_frame(protocol,code,unit,tx_symbols+n);
    if (protocol==EV1527) tx_symbols[n++]=ook_sync(unit);
    return emit_symbols(tx_symbols,n);
}

static bool emit_protocol_hold(int protocol,uint32_t code,int unit,uint32_t duration_ms) {
    if (protocol!=EV1527 && protocol!=PT2262) return false;
    int n = build_protocol_frame(protocol,code,unit,tx_hold_symbols);
    return emit_symbols_hold(tx_hold_symbols,(size_t)n,duration_ms);
}
