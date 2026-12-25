#pragma once
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "ir_state.h"

#define IR_EDGE_QUEUE_LEN 512
#define IR_FILTER_US 100
#define IR_IDLE_US IR_MAX_PULSE_US

static QueueHandle_t ir_edges;
static volatile unsigned ir_raw_edges,ir_filtered,ir_lost;
static bool ir_ready,ir_rx_suspended;
static bool ir_have_pending,ir_in_burst;
static int64_t ir_pending_us,ir_last_us;
static int ir_pending_level;
static IrFrame ir_rx_frame;
static bool ir_rx_overflow;

static void IRAM_ATTR ir_edge_isr(void *arg){
    (void)arg;
    uint64_t packed=((uint64_t)esp_timer_get_time()<<1) |
        (uint64_t)(gpio_get_level(IR_RX)?1:0);
    ir_raw_edges++;
    BaseType_t wake=pdFALSE;
    if(xQueueSendFromISR(ir_edges,&packed,&wake)!=pdTRUE)ir_lost++;
    if(wake)portYIELD_FROM_ISR();
}
static void ir_finish_burst(int64_t now){
    if(ir_rx_overflow)ir_too_long(now);
    else if(ir_rx_frame.n)ir_observe_frame(&ir_rx_frame,now);
    ir_rx_frame.n=0;
    ir_rx_overflow=false;
}
static void ir_consume_edge(int64_t us){
    if(ir_in_burst && us-ir_last_us>=IR_IDLE_US){
        ir_finish_burst(us);
        ir_in_burst=false;
    }
    if(!ir_in_burst){
        ir_in_burst=true;
        ir_last_us=us;
        ir_rx_frame.n=0;
        ir_rx_overflow=false;
        return;
    }
    int64_t dt=us-ir_last_us;
    if(dt<0)return;
    if(ir_rx_frame.n<IR_MAX_PULSES)
        ir_rx_frame.us[ir_rx_frame.n++]=(uint32_t)dt;
    else
        ir_rx_overflow=true;
    ir_last_us=us;
}
static void ir_feed_edge(int64_t us,int level){
    if(ir_have_pending && us-ir_pending_us<IR_FILTER_US && level!=ir_pending_level){
        ir_filtered+=2;
        ir_have_pending=false;
        return;
    }
    if(ir_have_pending)ir_consume_edge(ir_pending_us);
    ir_pending_us=us;
    ir_pending_level=level;
    ir_have_pending=true;
}
static void ir_flush_pending(int64_t now){
    if(ir_have_pending && now-ir_pending_us>=IR_FILTER_US){
        ir_consume_edge(ir_pending_us);
        ir_have_pending=false;
    }
}
static void ir_check_idle(int64_t now){
    ir_flush_pending(now);
    if(ir_in_burst && now-ir_last_us>=IR_IDLE_US){
        ir_finish_burst(now);
        ir_in_burst=false;
    }
}
static void ir_capture_task(void *arg){
    (void)arg;
    for(;;){
        uint64_t packed;
        bool got=xQueueReceive(ir_edges,&packed,pdMS_TO_TICKS(5))==pdTRUE;
        xSemaphoreTake(lock,portMAX_DELAY);
        if(ir_rx_suspended){
            xSemaphoreGive(lock);
            continue;
        }
        if(got){
            do{
                ir_feed_edge((int64_t)(packed>>1),(int)(packed&1));
            }while(xQueueReceive(ir_edges,&packed,0)==pdTRUE);
        }
        ir_check_idle(esp_timer_get_time());
        xSemaphoreGive(lock);
    }
}
static void ir_rx_suspend(void){
    if(!ir_ready)return;
    gpio_intr_disable(IR_RX);
    ir_rx_suspended=true;
    xQueueReset(ir_edges);
    ir_have_pending=false;
    ir_in_burst=false;
    ir_rx_frame.n=0;
    ir_rx_overflow=false;
}
static void ir_rx_resume(void){
    if(!ir_ready)return;
    xQueueReset(ir_edges);
    ir_have_pending=false;
    ir_in_burst=false;
    ir_rx_frame.n=0;
    ir_rx_overflow=false;
    ir_rx_suspended=false;
    gpio_intr_enable(IR_RX);
}
static bool ir_capture_start(void){
    ir_edges=xQueueCreate(IR_EDGE_QUEUE_LEN,sizeof(uint64_t));
    if(!ir_edges)return false;
    gpio_set_direction(IR_RX,GPIO_MODE_INPUT);
    gpio_set_pull_mode(IR_RX,GPIO_PULLUP_ONLY);
    gpio_set_intr_type(IR_RX,GPIO_INTR_ANYEDGE);
    gpio_intr_disable(IR_RX);
    if(gpio_isr_handler_add(IR_RX,ir_edge_isr,NULL)!=ESP_OK)return false;
    if(xTaskCreate(ir_capture_task,"ir_capture",4096,NULL,6,NULL)!=pdPASS){
        gpio_isr_handler_remove(IR_RX);
        return false;
    }
    ir_ready=true;
    gpio_intr_enable(IR_RX);
    return true;
}
