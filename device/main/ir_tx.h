#pragma once
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_heap_caps.h"
#include "ir_state.h"

#define IR_CARRIER_HZ 38000
#define IR_TX_CHUNK_US 30000

static bool emit_ir(const IrFrame *frame){
    if(!valid_ir_frame(frame))return false;
    size_t fields=0;
    uint32_t airtime=0;
    for(uint16_t i=0;i<frame->n;i++){
        fields+=(frame->us[i]+IR_TX_CHUNK_US-1)/IR_TX_CHUNK_US;
        airtime+=frame->us[i];
    }
    size_t symbols=(fields+1)/2;
    if(!symbols)return false;
    rmt_symbol_word_t *syms=heap_caps_malloc(symbols*sizeof *syms,MALLOC_CAP_8BIT);
    if(!syms)return false;
    size_t sym_idx=0,field=0;
    rmt_symbol_word_t cur={0};
    for(uint16_t i=0;i<frame->n;i++){
        uint32_t remain=frame->us[i];
        uint16_t level=(i&1)?0:1;
        while(remain>0){
            uint16_t chunk=remain>IR_TX_CHUNK_US?IR_TX_CHUNK_US:(uint16_t)remain;
            if((field&1)==0){
                cur.duration0=chunk;
                cur.level0=level;
                cur.duration1=0;
                cur.level1=level;
            }else{
                cur.duration1=chunk;
                cur.level1=level;
                if(sym_idx<symbols)syms[sym_idx++]=cur;
            }
            field++;
            remain-=chunk;
        }
    }
    if((field&1) && sym_idx<symbols)syms[sym_idx++]=cur;
    uint32_t wait_ms=(airtime+999)/1000+200;
    rmt_channel_handle_t channel=NULL;
    rmt_encoder_handle_t encoder=NULL;
    rmt_tx_channel_config_t config={
        .gpio_num=IR_TX,.clk_src=RMT_CLK_SRC_DEFAULT,.resolution_hz=1000000,
        .mem_block_symbols=96,.trans_queue_depth=1
    };
    config.flags.invert_out=IR_TX_ACTIVE_LOW;
    rmt_copy_encoder_config_t encoder_config={};
    rmt_carrier_config_t carrier={.frequency_hz=IR_CARRIER_HZ,.duty_cycle=0.33f};
    bool enabled=false,sent=false;
    if(rmt_new_tx_channel(&config,&channel)!=ESP_OK ||
       rmt_new_copy_encoder(&encoder_config,&encoder)!=ESP_OK ||
       rmt_apply_carrier(channel,&carrier)!=ESP_OK ||
       rmt_enable(channel)!=ESP_OK)goto cleanup;
    enabled=true;
    rmt_transmit_config_t transmit={};
    sent=rmt_transmit(channel,encoder,syms,sym_idx*sizeof *syms,&transmit)==ESP_OK &&
        rmt_tx_wait_all_done(channel,(int)wait_ms)==ESP_OK;
cleanup:
    if(enabled)rmt_disable(channel);
    if(encoder)rmt_del_encoder(encoder);
    if(channel)rmt_del_channel(channel);
    heap_caps_free(syms);
    gpio_set_level(IR_TX,IR_TX_ACTIVE_LOW?1:0);
    gpio_set_direction(IR_TX,GPIO_MODE_OUTPUT);
    return sent;
}
