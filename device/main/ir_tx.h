#pragma once
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ir_state.h"

#define IR_CARRIER_HZ 38000
#define IR_TX_CHUNK_US 30000

typedef struct {
    rmt_symbol_word_t *syms;
    size_t count;
    uint32_t airtime;
} IrSymbols;

static bool ir_build_symbols(const IrFrame *frame,IrSymbols *out){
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
    out->syms=syms;
    out->count=sym_idx;
    out->airtime=airtime;
    return true;
}

static bool ir_tx_open(rmt_channel_handle_t *channel,rmt_encoder_handle_t *encoder){
    rmt_tx_channel_config_t config={
        .gpio_num=IR_TX,.clk_src=RMT_CLK_SRC_DEFAULT,.resolution_hz=1000000,
        .mem_block_symbols=96,.trans_queue_depth=1
    };
    config.flags.invert_out=IR_TX_ACTIVE_LOW;
    rmt_copy_encoder_config_t encoder_config={};
    rmt_carrier_config_t carrier={.frequency_hz=IR_CARRIER_HZ,.duty_cycle=0.33f};
    if(rmt_new_tx_channel(&config,channel)!=ESP_OK ||
       rmt_new_copy_encoder(&encoder_config,encoder)!=ESP_OK ||
       rmt_apply_carrier(*channel,&carrier)!=ESP_OK ||
       rmt_enable(*channel)!=ESP_OK)return false;
    return true;
}

static bool ir_tx_send(rmt_channel_handle_t channel,rmt_encoder_handle_t encoder,
                       const IrSymbols *ir,int wait_ms){
    rmt_transmit_config_t transmit={};
    return rmt_transmit(channel,encoder,ir->syms,ir->count*sizeof *ir->syms,&transmit)==ESP_OK &&
        rmt_tx_wait_all_done(channel,wait_ms)==ESP_OK;
}

static void ir_tx_close(rmt_channel_handle_t channel,rmt_encoder_handle_t encoder,bool enabled){
    if(enabled)rmt_disable(channel);
    if(encoder)rmt_del_encoder(encoder);
    if(channel)rmt_del_channel(channel);
    gpio_set_level(IR_TX,IR_TX_ACTIVE_LOW?1:0);
    gpio_set_direction(IR_TX,GPIO_MODE_OUTPUT);
}

static bool emit_ir(const IrFrame *frame){
    IrSymbols ir={0};
    if(!ir_build_symbols(frame,&ir))return false;
    rmt_channel_handle_t channel=NULL;
    rmt_encoder_handle_t encoder=NULL;
    bool enabled=false,sent=false;
    if(ir_tx_open(&channel,&encoder)){
        enabled=true;
        sent=ir_tx_send(channel,encoder,&ir,(int)((ir.airtime+999)/1000)+200);
    }
    ir_tx_close(channel,encoder,enabled);
    heap_caps_free(ir.syms);
    return sent;
}

static bool emit_ir_hold(const IrFrame *frame,uint32_t duration_ms){
    IrSymbols ir={0};
    if(!ir_build_symbols(frame,&ir))return false;
    rmt_channel_handle_t channel=NULL;
    rmt_encoder_handle_t encoder=NULL;
    bool enabled=false,sent=false;
    if(ir_tx_open(&channel,&encoder)){
        enabled=true;
        sent=true;
        int wait_ms=(int)((ir.airtime+999)/1000)+200;
        int64_t end=esp_timer_get_time()+(int64_t)duration_ms*1000;
        while(esp_timer_get_time()<end){
            if(!ir_tx_send(channel,encoder,&ir,wait_ms)){
                sent=false;
                break;
            }
            int64_t left=end-esp_timer_get_time();
            if(left>0){
                int gap_ms=(int)(ir.airtime/1000/4);
                if(gap_ms<20)gap_ms=20;
                if(gap_ms>80)gap_ms=80;
                uint32_t wait_ms=left<(int64_t)gap_ms*1000?(uint32_t)(left/1000)+1:(uint32_t)gap_ms;
                vTaskDelay(pdMS_TO_TICKS(wait_ms));
            }
        }
    }
    ir_tx_close(channel,encoder,enabled);
    heap_caps_free(ir.syms);
    return sent;
}
