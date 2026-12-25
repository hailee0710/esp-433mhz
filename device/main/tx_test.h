#pragma once
#include "driver/rmt_tx.h"

enum { TX_REPEATS = 6, TX_SYMBOLS = 33 };
static rmt_symbol_word_t tx_symbols[TX_REPEATS * TX_SYMBOLS];
static int64_t next_tx_us;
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

static bool emit_symbols(rmt_symbol_word_t *symbols, size_t count) {
    // Verify CC1101 leaves the wire undriven before attaching RMT.
    if (readreg(0x02)!=0x2e || ioerr) return false;
    uint32_t airtime=0;
    for (size_t i=0; i<count; i++) airtime += symbols[i].duration0 + symbols[i].duration1;
    int wait_ms = airtime/1000 + 100;
    rmt_channel_handle_t channel = NULL;
    rmt_encoder_handle_t encoder = NULL;
    rmt_tx_channel_config_t config = {
        .gpio_num=GDO0,.clk_src=RMT_CLK_SRC_DEFAULT,.resolution_hz=1000000,
        .mem_block_symbols=192,.trans_queue_depth=1
    };
    rmt_copy_encoder_config_t encoder_config = {};
    rmt_transmit_config_t transmit = {};
    bool enabled = false, sent = false;
    if (rmt_new_tx_channel(&config,&channel)!=ESP_OK ||
        rmt_new_copy_encoder(&encoder_config,&encoder)!=ESP_OK ||
        rmt_enable(channel)!=ESP_OK) goto cleanup;
    enabled = true;
    ioerr = false;
    reg(0x36,-1); // SIDLE
    delayms(2);
    if ((readreg(0x35)&31)!=1 || ioerr ||
        readreg(0x02)!=0x2e || !set_ook_power()) goto cleanup;
    reg(0x35,-1); // STX
    delayms(3);
    if ((readreg(0x35)&31)!=0x13 || ioerr) goto cleanup;
    sent = rmt_transmit(channel,encoder,symbols,count*sizeof *symbols,&transmit)==ESP_OK &&
        rmt_tx_wait_all_done(channel,wait_ms)==ESP_OK;
cleanup:
    reg(0x36,-1);
    if (enabled) rmt_disable(channel);
    if (encoder) rmt_del_encoder(encoder);
    if (channel) rmt_del_channel(channel);
    gpio_set_direction(GDO0,GPIO_MODE_INPUT);
    ready = tune();
    return sent;
}

static rmt_symbol_word_t ook_sync(int unit) {
    return (rmt_symbol_word_t){.level0=1,.duration0=unit,.level1=0,.duration1=31*unit};
}

static bool emit_raw32(uint32_t code) {
    int n=0;
    for (int frame=0; frame<TX_REPEATS; frame++) {
        for (int bit=0; bit<32; bit++) {
            bool one = (code >> (31-bit)) & 1;
            tx_symbols[n++] = (rmt_symbol_word_t){
                .level0=1,.duration0=one?750:250,.level1=0,.duration1=one?250:750
            };
        }
        tx_symbols[n++] = (rmt_symbol_word_t){.level0=1,.duration0=250,.level1=0,.duration1=8500};
    }
    return emit_symbols(tx_symbols,n);
}

static bool emit_protocol(int protocol,uint32_t code,int unit) {
    if (protocol!=EV1527 && protocol!=PT2262) return false;
    int n=0;
    for (int frame=0; frame<TX_REPEATS; frame++) {
        if (protocol==EV1527) tx_symbols[n++]=ook_sync(unit);
        for (int bit=23; bit>=0; bit--) {
            bool one=(code>>bit)&1;
            tx_symbols[n++]=(rmt_symbol_word_t){
                .level0=1,.duration0=one?3*unit:unit,.level1=0,.duration1=one?unit:3*unit
            };
        }
        if (protocol==PT2262) tx_symbols[n++]=ook_sync(unit);
    }
    if (protocol==EV1527) tx_symbols[n++]=ook_sync(unit);
    return emit_symbols(tx_symbols,n);
}

static const char *send_fan_command(unsigned action){
    static unsigned sequence[18];
    if(action>=18||!profiles.codes[action])return "Nút chưa học.";
    if(learning>=0||pending_slot>=0||sw_learning>=0||sw_pending>=0||ir_learning>=0||ir_pending>=0)return "Hãy hoàn tất học trước.";
    if(!ready||ioerr)return "Kiểm tra CC1101.";
    if(esp_timer_get_time()<next_tx_us)return "Chờ 5 giây giữa hai lần phát.";
    next_tx_us=esp_timer_get_time()+5000000;
    uint32_t code=next_code(profiles.codes[action],sequence[action]);
    stop();
    bool sent=emit_raw32(code);
    listen_background();
    if(!sent)return "Không phát được RF.";
    sequence[action]++;
    observe_fan_code(code,false,esp_timer_get_time());
    return ready?"OK":"Đã phát, lỗi khôi phục thu RF.";
}

static const char *send_switch_command(unsigned action){
    if(action>=MAX_SWITCHES||!switches.slots[action].used)return "Nút chưa học.";
    if(learning>=0||pending_slot>=0||sw_learning>=0||sw_pending>=0||ir_learning>=0||ir_pending>=0)return "Hãy hoàn tất học trước.";
    if(!ready||ioerr)return "Kiểm tra CC1101.";
    if(esp_timer_get_time()<next_tx_us)return "Chờ 5 giây giữa hai lần phát.";
    next_tx_us=esp_timer_get_time()+5000000;
    SwitchCode code=switches.slots[action];
    stop();
    bool sent=emit_protocol(code.protocol,code.code,code.unit);
    listen_background();
    if(!sent)return "Không phát được RF.";
    return ready?"OK":"Đã phát, lỗi khôi phục thu RF.";
}
