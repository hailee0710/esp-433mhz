#include "sdkconfig.h"
#include "decode.h"
#include "fan_state.h"
#include "switch_state.h"
#define LIMIT 512
#define MAXF 256
#if CONFIG_IDF_TARGET_ESP32C3
#define EDGE_QUEUE_LEN 512
#else
#define EDGE_QUEUE_LEN 2048
#endif
typedef struct {int64_t us; int n,len,rssi,repeat,truncated; Decode decoded; int pulse[LIMIT];} Frame;
static Frame *frames,work;
static int count,head,overflow,noise,capacity;
static bool active, background;
static SemaphoreHandle_t lock;
static QueueHandle_t edges;
typedef struct {int64_t us; int level;} Edge;
static volatile unsigned lost, raw_edges;
static unsigned filtered;
static int filter_us=100, idle_us=20000;
static Edge pending;
static bool has_pending;
static int last_rssi;
static int64_t last;
static int level;
static void IRAM_ATTR edge(void *arg){
    Edge e={esp_timer_get_time(),gpio_get_level(GDO2)};
    raw_edges++;
    BaseType_t wake=pdFALSE;
    if(!xQueueSendFromISR(edges,&e,&wake))lost++;
    if(wake)portYIELD_FROM_ISR();
}
static int similar(Frame *a,Frame *b){
    if(a->n!=b->n||a->truncated||b->truncated)return 0;
    for(int i=0;i<a->n;i++)
        if(abs(a->pulse[i]-b->pulse[i])>50+abs(b->pulse[i])/5)return 0;
    return 1;
}
static void finish(void){
    if(work.n>=6){
        int prev=count?(head+capacity-1)%capacity:0;
        work.repeat=count&&similar(&work,&frames[prev])?frames[prev].repeat+1:1;
        work.decoded=decode(work.pulse,work.n,work.truncated);
        if (khz==433920 && !fsk) {
            if (work.decoded.protocol==RAW32) observe_fan_code(work.decoded.code,true,work.us);
            else observe_switch_code(&work.decoded,work.us);
        }
        if (!background && capacity) {
            // Ring buffer: keep receiving after it fills by overwriting the oldest frame.
            frames[head]=work;
            head=(head+1)%capacity;
            if(count<capacity)count++;
        }
    }else if(work.n)noise++;
    work.n=work.len=work.truncated=last=0;
}
static void consume(Edge e){
    if(last&&e.us-last>=idle_us)finish();
    if(!active)return;
    if(!last){
        work.us=e.us;
        work.rssi=last_rssi;
    }else if(work.n<LIMIT){
        int dt=e.us-last;
        work.pulse[work.n++]=level?dt:-dt;
        work.len+=dt;
        if (!level && e.level && dt >= 4000) {
            // Keep the sync low in the completed frame. The rising edge
            // also starts the next frame when the transmitter repeats.
            finish();
            if (!active) return;
            work.us=e.us;
            work.rssi=last_rssi;
        }
    }else if(!work.truncated){work.truncated=1;overflow++;}
    level=e.level;last=e.us;
}
static void filter_edge(Edge e) {
    if (has_pending && e.us-pending.us < filter_us && e.level != pending.level) {
        filtered += 2;
        has_pending = false;
        return;
    }
    if (has_pending) consume(pending);
    pending = e;
    has_pending = active;
}
static void drain(int budget){
    Edge e;
    while(active&&budget--&&xQueueReceive(edges,&e,0))filter_edge(e);
    if(active && has_pending && !uxQueueMessagesWaiting(edges) &&
       esp_timer_get_time()-pending.us >= filter_us) {
        consume(pending);
        has_pending=false;
    }
    if(active&&last&&esp_timer_get_time()-last>=idle_us&&!uxQueueMessagesWaiting(edges))finish();
}
static void capture(void *arg){
    for(;;){
        xSemaphoreTake(lock,portMAX_DELAY);
        if(active)drain(1024);
        xSemaphoreGive(lock);
        vTaskDelay(pdMS_TO_TICKS(3)+1);
    }
}
static void stop(void){
    gpio_intr_disable(GDO2);
    if(active){drain(2048);if(active)finish();}
    active=false;has_pending=false;xQueueReset(edges);
}

static void listen_background(void) {
    if (!ready || !capacity || !edges || active) return;
    count=head=0;
    background=true;
    active=true;
    gpio_intr_enable(GDO2);
}
