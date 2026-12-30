#include "esp_ota_ops.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "mbedtls/base64.h"
#include "board.h"
#include "radio.h"
#include "capture.h"
#include "ir_state.h"
#include "ir_capture.h"
#include "ir_tx.h"
#include "tx_test.h"
#include "ota_web.h"
#include "layout.h"
#include "tx_seq.h"
#include "ir_store.h"
#include "backup_format.h"
#include "nvs.h"
#include <stdarg.h>
#include <stdlib.h>
extern const char ui[] asm("_binary_index_html_start");
static char auth[160]="Basic ",key[64],username[33]="admin";
#define PASS_MIN 10
#define PASS_MAX 63
#define USER_MIN 1
#define USER_MAX 32
static bool valid_password(const char *s){
    size_t n=strlen(s);
    if(n<PASS_MIN || n>PASS_MAX)return false;
    for(size_t i=0;i<n;i++)if((unsigned char)s[i]<33||(unsigned char)s[i]>126)return false;
    return true;
}
static bool valid_username(const char *s){
    size_t n=strlen(s);
    if(n<USER_MIN || n>USER_MAX)return false;
    for(size_t i=0;i<n;i++){
        unsigned char c=(unsigned char)s[i];
        if(c<33||c>126||c==':'||c=='"'||c=='\\')return false;
    }
    return true;
}
static void rebuild_auth(void){
    char plain[104];size_t len=0;
    snprintf(plain,sizeof plain,"%s:%s",username,key);
    memset(auth+6,0,sizeof(auth)-6);
    mbedtls_base64_encode((unsigned char*)auth+6,sizeof(auth)-7,&len,(unsigned char*)plain,strlen(plain));
    auth[6+len]=0;
}
static void set_key(const char *s){
    strncpy(key,s,PASS_MAX);key[PASS_MAX]=0;
    rebuild_auth();
}
static int tries;
static volatile bool linked,configured;
static esp_netif_t *sta;
static void network(void *p,esp_event_base_t base,int32_t id,void *data){
    if(base==IP_EVENT){linked=true;tries=0;}
    else linked=false;
}
static void provision(void){
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();sta=esp_netif_create_default_wifi_sta();
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,network,NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,network,NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    wifi_config_t ap={0},saved={0};
    esp_wifi_get_config(WIFI_IF_AP,&ap);
    ap.ap.password[PASS_MAX]=0;
    if(strcmp((char*)ap.ap.ssid,"VP-Fan-Setup")||!valid_password((char*)ap.ap.password)){
        memset(&ap,0,sizeof ap);
        strcpy((char*)ap.ap.ssid,"VP-Fan-Setup");
        snprintf((char*)ap.ap.password,PASS_MAX+1,"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
        ap.ap.max_connection=3;ap.ap.authmode=WIFI_AUTH_WPA2_PSK;ap.ap.channel=1;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));
    }
    set_key((char*)ap.ap.password);
    esp_wifi_get_config(WIFI_IF_STA,&saved);configured=saved.sta.ssid[0]!=0;
    ESP_ERROR_CHECK(esp_wifi_start());
}

static nvs_handle_t store;
static bool save_layout(const Layout *next){
    if(!valid_layout(next)||nvs_set_blob(store,"layout",next,sizeof *next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    layout=*next;
    return true;
}
static int free_device_slot(const Layout *l){
    for(int i=0;i<MAX_DEVICES;i++)if(!l->devices[i].id)return i;
    return -1;
}
static int free_button_slot(const Layout *l){
    for(int i=0;i<MAX_BUTTONS;i++)if(!l->buttons[i].id)return i;
    return -1;
}
static bool parse_id(const char *p,uint16_t *id,const char **rest){
    char *end;
    long value=strtol(p,&end,10);
    if(end==p||value<=0||value>65535)return false;
    if(rest && *end==':')*rest=end+1;
    else if(rest)return false;
    else if(*end)return false;
    *id=(uint16_t)value;
    return true;
}

// IR frame lưu theo thế hệ + id nút: key "ir<gen>_<btn_id>".
static IrFrame ir_tx_frame;
static bool read_ir_frame_nolock(uint16_t gen,uint16_t id,uint16_t n,IrFrame *f){
    if(n<IR_MIN_PULSES||n>IR_MAX_PULSES)return false;
    f->n=n;
    char k[16];ir_store_key(k,sizeof k,gen,id);
    size_t len=(size_t)n*sizeof(uint32_t);
    if(nvs_get_blob(store,k,f->us,&len)!=ESP_OK||len!=(size_t)n*sizeof(uint32_t))return false;
    return valid_ir_frame(f);
}
static bool backup_read_ir_frame(uint16_t gen,uint16_t id,uint16_t n,IrFrame *f){
    xSemaphoreTake(lock,portMAX_DELAY);
    bool ok=read_ir_frame_nolock(gen,id,n,f);
    xSemaphoreGive(lock);
    return ok;
}
static int nvs_read_cb(const char *key,void *buf,size_t *len){
    return nvs_get_blob(store,key,buf,len)==ESP_OK?0:-1;
}
static int nvs_write_cb(const char *key,const void *buf,size_t len){
    return nvs_set_blob(store,key,buf,len)==ESP_OK?0:-1;
}
static int nvs_erase_cb(const char *key){
    return nvs_erase_key(store,key)==ESP_OK?0:-1;
}
static int nvs_commit_cb(void){
    return nvs_commit(store)==ESP_OK?0:-1;
}
static const IrStoreOps ir_ops={nvs_read_cb,nvs_write_cb,nvs_erase_cb,nvs_commit_cb};

// Phát lệnh: hold_ms=0 phát 1 burst đồng bộ; hold_ms>0 chạy task riêng phát
// liên tục đến hết thời gian, không chặn HTTP.
typedef struct {
    uint8_t kind;
    uint16_t hold_ms;
    uint32_t code;
    uint16_t unit;
    uint16_t btn_id;
} TxJob;
static TxJob tx_job;
static TxSeq tx_seq;

static void tx_hold_task(void *arg){
    (void)arg;
    TxJob job=tx_job;
    bool sent=false;
    if(job.kind==BTN_RAW32)sent=emit_raw32_hold(job.code,job.hold_ms);
    else if(job.kind==BTN_EV1527)sent=emit_protocol_hold(EV1527,job.code,job.unit,job.hold_ms);
    else if(job.kind==BTN_PT2262)sent=emit_protocol_hold(PT2262,job.code,job.unit,job.hold_ms);
    else if(job.kind==BTN_IR)sent=emit_ir_hold(&ir_tx_frame,job.hold_ms);
    xSemaphoreTake(lock,portMAX_DELAY);
    if(sent && job.kind==BTN_RAW32)tx_seq_inc(&tx_seq,&layout,job.btn_id);
    tx_hold_active=false;
    tx_hold_btn=0;
    tx_hold_end_us=0;
    notice=sent?"Đã phát lệnh.":"Không phát được tín hiệu.";
    if(job.kind==BTN_IR)ir_rx_resume();
    else listen_background();
    xSemaphoreGive(lock);
    vTaskDelete(NULL);
}

static const char *send_button_action(const char *p){
    uint16_t id;
    if(!parse_id(p,&id,NULL))return "Sai lệnh.";
    int bi=layout_find_button(&layout,id);
    if(bi<0)return "Không tìm thấy nút.";
    const LayoutButton *b=&layout.buttons[bi];
    if(b->dev>=MAX_DEVICES||!layout.devices[b->dev].id)return "Dữ liệu không hợp lệ.";
    if(b->kind==BTN_EMPTY)return "Nút chưa học.";
    if(rf_learning>=0||rf_pending>=0||ir_learning>=0||ir_pending>=0)
        return "Hãy hoàn tất học trước.";
    if(tx_hold_active)return "Đang phát lệnh giữ.";
    bool is_ir=b->kind==BTN_IR;
    if(is_ir){
        if(!read_ir_frame_nolock(layout.ir_gen,b->id,b->unit,&ir_tx_frame))return "Không đọc được lệnh IR.";
    }else{
        if(!ready||ioerr)return "Kiểm tra CC1101.";
        if(esp_timer_get_time()<next_tx_us)return "Chờ 5 giây giữa hai lần phát.";
    }
    uint32_t code=b->code;
    if(b->kind==BTN_RAW32){
        uint32_t *seqp=tx_seq_ref(&tx_seq,&layout,b->id);
        code=rf_next_code(b->code,seqp?*seqp:0);
    }
    int64_t now=esp_timer_get_time();
    if(b->hold_ms>0){
        if(is_ir)ir_rx_suspend();
        else stop();
        tx_job=(TxJob){.kind=b->kind,.hold_ms=b->hold_ms,.code=code,.unit=b->unit,.btn_id=b->id};
        tx_hold_active=true;
        tx_hold_btn=b->id;
        tx_hold_end_us=now+(int64_t)b->hold_ms*1000;
        if(!is_ir)next_tx_us=tx_hold_end_us+5000000;
        notice="Đang phát lệnh giữ…";
        if(xTaskCreate(tx_hold_task,"txhold",4096,NULL,5,NULL)!=pdPASS){
            tx_hold_active=false;
            tx_hold_btn=0;
            tx_hold_end_us=0;
            if(is_ir)ir_rx_resume();else listen_background();
            return "Không tạo được tác vụ phát.";
        }
        return "OK";
    }
    if(is_ir){
        ir_rx_suspend();
        bool sent=emit_ir(&ir_tx_frame);
        ir_rx_resume();
        if(!sent)return "Không phát được tín hiệu IR.";
        notice="Đã phát lệnh IR.";
        return "OK";
    }
    next_tx_us=now+5000000;
    stop();
    bool sent=false;
    if(b->kind==BTN_RAW32){
        sent=emit_raw32(code);
        if(sent)tx_seq_inc(&tx_seq,&layout,b->id);
    }else{
        sent=emit_protocol(b->kind==BTN_EV1527?EV1527:PT2262,b->code,b->unit);
    }
    listen_background();
    if(!sent)return "Không phát được RF.";
    notice="Đã phát RF · chưa xác nhận";
    return ready?"OK":"Đã phát, lỗi khôi phục thu RF.";
}

static void cancel_all_learning(void){
    rf_cancel_learning();
    cancel_ir_learning();
}
static const char *add_device_action(const char *p){
    const char *colon=strchr(p,':');
    if(!colon)return "Sai lệnh.";
    size_t tlen=(size_t)(colon-p);
    int type=-1;
    if(tlen==2 && !strncmp(p,"rf",2))type=DEV_RF;
    else if(tlen==2 && !strncmp(p,"ir",2))type=DEV_IR;
    else return "Loại thiết bị không hợp lệ.";
    const char *name=colon+1;
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    int slot=free_device_slot(&layout);
    if(slot<0)return "Đã đủ thiết bị.";
    Layout next=layout;
    LayoutDevice *d=&next.devices[slot];
    memset(d,0,sizeof *d);
    d->id=layout_alloc_id(&next,true);
    if(!d->id)return "Đã hết ID thiết bị.";
    d->type=(uint8_t)type;
    strcpy(d->name,name);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã thêm thiết bị.";
    return "OK";
}
static const char *add_button_action(const char *p){
    uint16_t devid;const char *rest;
    if(!parse_id(p,&devid,&rest))return "Sai lệnh.";
    char *end;long hold=strtol(rest,&end,10);
    if(end==rest||*end!=':'||hold<0||hold>BUTTON_HOLD_MAX_MS)
        return "Thời gian giữ phải từ 0 đến 10000 ms.";
    const char *name=end+1;
    int di=layout_find_device(&layout,devid);
    if(di<0)return "Không tìm thấy thiết bị.";
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    int bi=free_button_slot(&layout);
    if(bi<0)return "Đã đủ nút.";
    Layout next=layout;
    LayoutButton *b=&next.buttons[bi];
    memset(b,0,sizeof *b);
    b->id=layout_alloc_id(&next,false);
    if(!b->id)return "Đã hết ID nút.";
    b->dev=(uint8_t)di;
    b->kind=BTN_EMPTY;
    b->hold_ms=(uint16_t)hold;
    strcpy(b->name,name);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã thêm nút.";
    return "OK";
}
static const char *rename_device_action(const char *p){
    uint16_t id;const char *name;
    if(!parse_id(p,&id,&name))return "Sai lệnh.";
    int di=layout_find_device(&layout,id);
    if(di<0)return "Không tìm thấy thiết bị.";
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    Layout next=layout;
    memset(next.devices[di].name,0,LAYOUT_NAME_LEN);
    strcpy(next.devices[di].name,name);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã đổi tên thiết bị.";
    return "OK";
}
static const char *rename_button_action(const char *p){
    uint16_t id;const char *name;
    if(!parse_id(p,&id,&name))return "Sai lệnh.";
    int bi=layout_find_button(&layout,id);
    if(bi<0)return "Không tìm thấy nút.";
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    Layout next=layout;
    memset(next.buttons[bi].name,0,LAYOUT_NAME_LEN);
    strcpy(next.buttons[bi].name,name);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã đổi tên nút.";
    return "OK";
}
static const char *hold_button_action(const char *p){
    uint16_t id;const char *rest;
    if(!parse_id(p,&id,&rest))return "Sai lệnh.";
    char *end;long hold=strtol(rest,&end,10);
    if(end==rest||*end||hold<0||hold>BUTTON_HOLD_MAX_MS)
        return "Thời gian giữ phải từ 0 đến 10000 ms.";
    int bi=layout_find_button(&layout,id);
    if(bi<0)return "Không tìm thấy nút.";
    if(layout.buttons[bi].hold_ms!=(uint16_t)hold){
        Layout next=layout;
        next.buttons[bi].hold_ms=(uint16_t)hold;
        if(!save_layout(&next))return "Không lưu được.";
    }
    notice="Đã cập nhật thời gian giữ.";
    return "OK";
}
static const char *delete_device_action(const char *p){
    uint16_t id;
    if(!parse_id(p,&id,NULL))return "Sai lệnh.";
    int di=layout_find_device(&layout,id);
    if(di<0)return "Không tìm thấy thiết bị.";
    cancel_all_learning();
    bool erased=false;
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&layout.buttons[i];
        if(!b->id||b->dev!=di||b->kind!=BTN_IR)continue;
        char k[16];ir_store_key(k,sizeof k,layout.ir_gen,b->id);
        tx_seq_reset(&tx_seq,b->id);
        if(nvs_erase_key(store,k)==ESP_OK)erased=true;
    }
    if(erased)nvs_commit(store);
    Layout next=layout;
    for(int i=0;i<MAX_BUTTONS;i++)
        if(next.buttons[i].id && next.buttons[i].dev==di)next.buttons[i].id=0;
    next.devices[di].id=0;
    layout_compact(&next);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã xóa thiết bị.";
    return "OK";
}
static const char *delete_button_action(const char *p){
    uint16_t id;
    if(!parse_id(p,&id,NULL))return "Sai lệnh.";
    int bi=layout_find_button(&layout,id);
    if(bi<0)return "Không tìm thấy nút.";
    const LayoutButton b=layout.buttons[bi];
    cancel_all_learning();
    tx_seq_reset(&tx_seq,b.id);
    if(b.kind==BTN_IR){
        char k[16];ir_store_key(k,sizeof k,layout.ir_gen,b.id);
        if(nvs_erase_key(store,k)==ESP_OK)nvs_commit(store);
    }
    Layout next=layout;
    next.buttons[bi].id=0;
    layout_compact(&next);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã xóa nút.";
    return "OK";
}
static const char *learn_button_action(const char *p){
    uint16_t id;
    if(!parse_id(p,&id,NULL))return "Sai lệnh.";
    int bi=layout_find_button(&layout,id);
    if(bi<0)return "Không tìm thấy nút.";
    const LayoutButton *b=&layout.buttons[bi];
    if(b->dev>=MAX_DEVICES||!layout.devices[b->dev].id)return "Dữ liệu không hợp lệ.";
    uint8_t dtype=layout.devices[b->dev].type;
    cancel_all_learning();
    if(dtype==DEV_RF){
        if(!ready||!active||ioerr)return "Chưa thu được RF. Kiểm tra CC1101.";
        rf_begin_learning(id,esp_timer_get_time());
    }else if(dtype==DEV_IR){
        if(!ir_ready)return "Không thu được tín hiệu IR.";
        begin_ir_learning(id,esp_timer_get_time());
    }else return "Loại thiết bị không hợp lệ.";
    return "OK";
}
static const char *save_pending_learning(void){
    if(rf_pending>=0){
        int bi=layout_find_button(&layout,rf_pending);
        if(bi<0){rf_cancel_learning();return "Nút không còn tồn tại.";}
        Layout next=layout;
        LayoutButton *b=&next.buttons[bi];
        b->kind=rf_pending_kind;
        b->code=rf_pending_code;
        b->unit=rf_pending_unit;
        if(!save_layout(&next))return "Không lưu được.";
        tx_seq_reset(&tx_seq,b->id);
        rf_cancel_learning();
        notice="Đã lưu mã học trên ESP.";
        return "OK";
    }
    if(ir_pending>=0){
        int bi=layout_find_button(&layout,ir_pending);
        if(bi<0||!valid_ir_frame(&ir_frame)){cancel_ir_learning();return "Lệnh IR không hợp lệ.";}
        Layout next;
        if(!ir_store_save(&ir_ops,&layout,bi,&ir_frame,&next))return "Không lưu được.";
        layout=next;
        tx_seq_reset(&tx_seq,layout.buttons[bi].id);
        cancel_ir_learning();
        notice="Đã lưu lệnh IR trên ESP.";
        return "OK";
    }
    return "Chưa có nút chờ lưu.";
}
static const char *action(char *body){
    if(restoring)return "Đang khôi phục bản sao.";
    if(backing_up)return "Đang tạo bản sao.";
    if(ota_busy)return "Đang cập nhật firmware.";
    if(tx_hold_active)return "Đang phát lệnh giữ.";
    if(!strcmp(body,"cancel")){
        cancel_all_learning();notice="Đã hủy.";return "OK";
    }
    if(!strcmp(body,"save"))return save_pending_learning();
    if(!strncmp(body,"adddev:",7))return add_device_action(body+7);
    if(!strncmp(body,"addbtn:",7))return add_button_action(body+7);
    if(!strncmp(body,"namedev:",8))return rename_device_action(body+8);
    if(!strncmp(body,"namebtn:",8))return rename_button_action(body+8);
    if(!strncmp(body,"holdbtn:",8))return hold_button_action(body+8);
    if(!strncmp(body,"deldev:",7))return delete_device_action(body+7);
    if(!strncmp(body,"delbtn:",7))return delete_button_action(body+7);
    if(!strncmp(body,"learnbtn:",9))return learn_button_action(body+9);
    if(!strncmp(body,"txbtn:",6))return send_button_action(body+6);
    if(!strncmp(body,"wifi\n",5)){
        char *pass=strchr(body+5,'\n');
        if(!pass||pass==body+5||pass-body-5>32||strlen(pass+1)>63||strlen(pass+1)<8)return "Kiểm tra Wi-Fi.";
        wifi_config_t c={0};memcpy(c.sta.ssid,body+5,pass-body-5);strcpy((char*)c.sta.password,pass+1);
        configured=false;esp_wifi_disconnect();linked=false;
        configured=esp_wifi_set_config(WIFI_IF_STA,&c)==ESP_OK;
        return configured?"OK":"Lỗi lưu Wi-Fi.";
    }
    if(!strncmp(body,"password:",9)){
        const char *s=body+9;
        if(!valid_password(s))
            return "Dùng ít nhất 10 ký tự chữ, số hoặc ký tự đặc biệt (tối đa 63, không dấu cách).";
        wifi_config_t ap={0};
        if(esp_wifi_get_config(WIFI_IF_AP,&ap)!=ESP_OK)return "Lỗi đọc AP.";
        memset(ap.ap.password,0,sizeof ap.ap.password);
        strncpy((char*)ap.ap.password,s,PASS_MAX);
        if(esp_wifi_set_config(WIFI_IF_AP,&ap)!=ESP_OK)return "Lỗi lưu AP.";
        set_key(s);
        return "OK";
    }
    if(!strncmp(body,"user:",5)){
        const char *s=body+5;
        if(!valid_username(s))
            return "Tên đăng nhập 1–32 ký tự ASCII, không dấu cách, dấu hai chấm, nháy kép hoặc gạch chéo ngược.";
        if(nvs_set_str(store,"user",s)!=ESP_OK||nvs_commit(store)!=ESP_OK)
            return "Lỗi lưu tên đăng nhập.";
        strcpy(username,s);
        rebuild_auth();
        return "OK";
    }
    return "Lệnh không hợp lệ.";
}

// Backup v3: Layout (thiết bị/nút/mã RF/fixed/hold) + từng frame IR theo id nút.
static bool read_exact(httpd_req_t *r,void *buf,size_t len){
    size_t done=0;
    while(done<len){
        int n=httpd_req_recv(r,(char*)buf+done,len-done);
        if(n<=0)return false;
        done+=(size_t)n;
    }
    return true;
}
static esp_err_t restore_error(httpd_req_t *r,const char *msg){
    httpd_resp_set_type(r,"text/plain; charset=utf-8");
    httpd_resp_set_status(r,"409 Conflict");
    return httpd_resp_sendstr(r,msg);
}
static void finish_restoring(void){
    xSemaphoreTake(lock,portMAX_DELAY);
    restoring=false;
    xSemaphoreGive(lock);
}
static esp_err_t send_backup(httpd_req_t *r){
    xSemaphoreTake(lock,portMAX_DELAY);
    if(restoring || ota_busy){
        xSemaphoreGive(lock);
        return restore_error(r,"Đang bận, thử lại sau.");
    }
    backing_up=true;
    Layout *meta=malloc(sizeof *meta);
    IrFrame *frame=malloc(sizeof *frame);
    if(!meta||!frame){
        backing_up=false;
        xSemaphoreGive(lock);
        free(meta);free(frame);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Out of memory");
    }
    *meta=layout;
    xSemaphoreGive(lock);
    uint32_t total=(uint32_t)(sizeof(BackupHeader)+sizeof(Layout));
    uint16_t frames=0;
    bool valid=true;
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&meta->buttons[i];
        if(!b->id||b->kind!=BTN_IR)continue;
        if(!backup_read_ir_frame(meta->ir_gen,b->id,b->unit,frame)){valid=false;break;}
        total+=sizeof(BackupFrame)+(uint32_t)b->unit*sizeof(uint32_t);
        frames++;
    }
    if(!valid || total>BACKUP_MAX_SIZE){
        free(meta);free(frame);
        xSemaphoreTake(lock,portMAX_DELAY);
        backing_up=false;
        xSemaphoreGive(lock);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Backup data invalid");
    }
    BackupHeader hdr={0};
    hdr.magic=BACKUP_MAGIC;
    hdr.version=BACKUP_VERSION;
    hdr.frames=frames;
    hdr.total_size=total;
    hdr.layout_size=(uint32_t)sizeof(Layout);
    httpd_resp_set_type(r,"application/octet-stream");
    httpd_resp_set_hdr(r,"Content-Disposition","attachment; filename=fans.vpf");
    bool ok=httpd_resp_send_chunk(r,(const char*)&hdr,sizeof hdr)==ESP_OK;
    if(ok)ok=httpd_resp_send_chunk(r,(const char*)meta,sizeof *meta)==ESP_OK;
    for(int i=0;i<MAX_BUTTONS && ok;i++){
        const LayoutButton *b=&meta->buttons[i];
        if(!b->id||b->kind!=BTN_IR)continue;
        if(!backup_read_ir_frame(meta->ir_gen,b->id,b->unit,frame)){ok=false;break;}
        BackupFrame info={b->id,b->unit};
        ok=httpd_resp_send_chunk(r,(const char*)&info,sizeof info)==ESP_OK;
        if(ok)ok=httpd_resp_send_chunk(r,(const char*)frame->us,
            (size_t)b->unit*sizeof(uint32_t))==ESP_OK;
    }
    if(ok)ok=httpd_resp_send_chunk(r,NULL,0)==ESP_OK;
    free(meta);free(frame);
    xSemaphoreTake(lock,portMAX_DELAY);
    backing_up=false;
    xSemaphoreGive(lock);
    return ok?ESP_OK:ESP_FAIL;
}
static esp_err_t receive_restore(httpd_req_t *r){
    if(!httpd_req_get_hdr_value_len(r,"X-Fan"))
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Missing upload header");
    if(!r->content_len || r->content_len>BACKUP_MAX_SIZE)
        return restore_error(r,"Tệp sao lưu không hợp lệ.");
    if(r->content_len<sizeof(BackupHeader))
        return restore_error(r,"Tệp sao lưu cũ hoặc không hợp lệ. Hãy học lại và tạo bản sao mới.");
    xSemaphoreTake(lock,portMAX_DELAY);
    if(restoring || backing_up || tx_hold_active || ota_busy){
        xSemaphoreGive(lock);
        return restore_error(r,"Đang bận, thử lại sau.");
    }
    restoring=true;
    xSemaphoreGive(lock);
    BackupHeader hdr;
    bool ok=read_exact(r,&hdr,sizeof hdr);
    if(ok && (hdr.magic!=BACKUP_MAGIC || hdr.version!=BACKUP_VERSION)){
        finish_restoring();
        return restore_error(r,"Bản sao cũ không tương thích. Hãy học lại và tạo bản sao mới.");
    }
    if(ok && (hdr.total_size!=r->content_len || hdr.layout_size!=sizeof(Layout) ||
              hdr.frames>MAX_BUTTONS))ok=false;
    if(!ok){
        finish_restoring();
        return restore_error(r,"Tệp sao lưu không hợp lệ.");
    }
    typedef struct {
        Layout l;
        IrFrame f;
    } RestoreBuf;
    RestoreBuf *buf=malloc(sizeof *buf);
    if(!buf){
        finish_restoring();
        return restore_error(r,"Thiếu bộ nhớ.");
    }
    bool read_ok=read_exact(r,&buf->l,sizeof buf->l) && valid_layout(&buf->l);
    uint16_t new_gen=0;
    if(read_ok){
        xSemaphoreTake(lock,portMAX_DELAY);
        buf->l.ir_gen=ir_store_next_gen(layout.ir_gen);
        xSemaphoreGive(lock);
        new_gen=buf->l.ir_gen;
        read_ok=valid_layout(&buf->l);
    }
    uint32_t consumed=0;
    bool seen[MAX_BUTTONS]={false};
    uint16_t frames_read=0;
    if(read_ok){
        consumed=(uint32_t)(sizeof(BackupHeader)+sizeof(Layout));
        for(;frames_read<hdr.frames && read_ok;frames_read++){
            BackupFrame info;
            if(!read_exact(r,&info,sizeof info)){read_ok=false;break;}
            if(info.btn_id==0 || info.n<IR_MIN_PULSES || info.n>IR_MAX_PULSES){read_ok=false;break;}
            int bi=layout_find_button(&buf->l,info.btn_id);
            if(bi<0 || seen[bi] || buf->l.buttons[bi].kind!=BTN_IR ||
               buf->l.buttons[bi].unit!=info.n){read_ok=false;break;}
            seen[bi]=true;
            if(!read_exact(r,buf->f.us,(size_t)info.n*sizeof(uint32_t))){read_ok=false;break;}
            buf->f.n=info.n;
            if(!valid_ir_frame(&buf->f)){read_ok=false;break;}
            char key[16];ir_store_key(key,sizeof key,new_gen,info.btn_id);
            xSemaphoreTake(lock,portMAX_DELAY);
            bool staged=nvs_set_blob(store,key,buf->f.us,(size_t)info.n*sizeof(uint32_t))==ESP_OK;
            xSemaphoreGive(lock);
            if(!staged){read_ok=false;break;}
            consumed+=sizeof(BackupFrame)+(uint32_t)info.n*sizeof(uint32_t);
        }
        if(read_ok){
            if(consumed!=hdr.total_size || frames_read!=hdr.frames)read_ok=false;
            for(int i=0;i<MAX_BUTTONS && read_ok;i++){
                const LayoutButton *b=&buf->l.buttons[i];
                if(b->id && b->kind==BTN_IR && !seen[i])read_ok=false;
            }
        }
    }
    bool committed=false;
    if(read_ok){
        xSemaphoreTake(lock,portMAX_DELAY);
        if(ir_store_activate(&ir_ops,&layout,&buf->l)){
            committed=true;
            layout=buf->l;
            tx_seq_clear(&tx_seq);
            cancel_all_learning();
            notice="Đã khôi phục bản sao.";
        }
        xSemaphoreGive(lock);
    }else{
        xSemaphoreTake(lock,portMAX_DELAY);
        if(new_gen){
            for(int i=0;i<MAX_BUTTONS;i++){
                const LayoutButton *b=&buf->l.buttons[i];
                if(!b->id || b->kind!=BTN_IR)continue;
                char k[16];ir_store_key(k,sizeof k,new_gen,b->id);
                nvs_erase_key(store,k);
            }
            nvs_commit(store);
        }
        xSemaphoreGive(lock);
    }
    free(buf);
    finish_restoring();
    if(!committed)return restore_error(r,"Tệp sao lưu không hợp lệ hoặc lỗi lưu.");
    return httpd_resp_sendstr(r,"OK");
}
static void json_append(char *out,size_t cap,int *len,const char *fmt,...){
    if(*len<0 || (size_t)*len>=cap){*len=-1;return;}
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(out+*len,cap-(size_t)*len,fmt,ap);
    va_end(ap);
    if(n<0 || (size_t)n>=cap-(size_t)*len){*len=-1;return;}
    *len+=n;
}
static const char *kind_name(uint8_t kind){
    switch(kind){
        case BTN_RAW32:return "raw32";
        case BTN_EV1527:return "ev1527";
        case BTN_PT2262:return "pt2262";
        case BTN_IR:return "ir";
        default:return "none";
    }
}
static esp_err_t handle(httpd_req_t *r){
    char h[160],body[256]={0};
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    if(httpd_req_get_hdr_value_str(r,"Authorization",h,sizeof h)!=ESP_OK||strcmp(h,auth)){
        httpd_resp_set_status(r,"401 Unauthorized");
        httpd_resp_set_hdr(r,"WWW-Authenticate","Basic realm=\"Device\"");
        return httpd_resp_sendstr(r,"Unauthorized");
    }
    if(!strcmp(r->uri,"/"))return httpd_resp_sendstr(r,ui);
    if(!strcmp(r->uri,"/ota"))return receive_ota(r);
    if(!strcmp(r->uri,"/backup")&&r->method==HTTP_GET)return send_backup(r);
    if(!strcmp(r->uri,"/restore")&&r->method==HTTP_POST)return receive_restore(r);
    if(r->method==HTTP_POST){
        if(!httpd_req_get_hdr_value_len(r,"X-Fan")||!r->content_len||r->content_len>=sizeof body)return ESP_FAIL;
        for(size_t i=0;i<r->content_len;){
            int n=httpd_req_recv(r,body+i,r->content_len-i);
            if(n<=0)return ESP_FAIL;
            i+=n;
        }
    }
    xSemaphoreTake(lock,portMAX_DELAY);
    int64_t now=esp_timer_get_time();
    rf_expire_learning(now);
    expire_ir_learning(now);
    if(r->method==HTTP_POST){
        const char *msg=action(body);
        xSemaphoreGive(lock);
        httpd_resp_set_type(r,"text/plain; charset=utf-8");
        if(strcmp(msg,"OK"))httpd_resp_set_status(r,"409 Conflict");
        return httpd_resp_sendstr(r,msg);
    }
    esp_netif_ip_info_t ip={0};
    esp_netif_get_ip_info(sta,&ip);
    wifi_config_t wc={0};
    esp_wifi_get_config(WIFI_IF_STA,&wc);
    char wifi_json[3*32+1];int wi=0;
    for(int i=0;i<32 && wc.sta.ssid[i] && wi<(int)sizeof wifi_json-2;i++){
        unsigned char c=wc.sta.ssid[i];
        if(c=='"'||c=='\\'){wifi_json[wi++]='\\';wifi_json[wi++]=(char)c;}
        else if(c<32||c==127)wifi_json[wi++]='?';
        else wifi_json[wi++]=(char)c;
    }
    wifi_json[wi]=0;
    int learning=rf_learning>=0?rf_learning:ir_learning;
    int pending=rf_pending>=0?rf_pending:ir_pending;
    int hold_btn=0,hold_ms=0;
    if(tx_hold_active){
        hold_btn=(int)tx_hold_btn;
        int64_t rem=tx_hold_end_us-esp_timer_get_time();
        if(rem<0)rem=0;
        hold_ms=(int)((rem+999)/1000);
    }
    char *json=malloc(16384);
    if(!json){
        xSemaphoreGive(lock);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Out of memory");
    }
    int len=0;
    json_append(json,16384,&len,
        "{\"listening\":%s,\"ir_ready\":%s,\"learning\":%d,\"pending\":%d,"
        "\"tx_hold_btn\":%d,\"tx_hold_ms\":%d,\"user\":\"%s\",\"devices\":[",
        (active&&ready&&!ioerr)?"true":"false",ir_ready?"true":"false",
        learning,pending,hold_btn,hold_ms,username);
    bool first_dev=true;
    for(int i=0;i<MAX_DEVICES;i++){
        const LayoutDevice *d=&layout.devices[i];
        if(!d->id)continue;
        const char *type=d->type==DEV_RF?"rf":"ir";
        json_append(json,16384,&len,
            "%s{\"id\":%u,\"name\":\"%s\",\"type\":\"%s\",\"buttons\":[",
            first_dev?"":",",(unsigned)d->id,d->name,type);
        first_dev=false;
        bool first_btn=true;
        for(int j=0;j<MAX_BUTTONS;j++){
            const LayoutButton *btn=&layout.buttons[j];
            if(!btn->id || btn->dev!=i)continue;
            bool learned=btn->kind!=BTN_EMPTY;
            json_append(json,16384,&len,
                "%s{\"id\":%u,\"name\":\"%s\",\"kind\":\"%s\",\"learned\":%s,\"hold_ms\":%u}",
                first_btn?"":",",(unsigned)btn->id,btn->name,kind_name(btn->kind),
                learned?"true":"false",(unsigned)btn->hold_ms);
            first_btn=false;
        }
        json_append(json,16384,&len,"]}");
    }
    json_append(json,16384,&len,
        "],\"notice\":\"%s\",\"ip\":\"" IPSTR "\",\"wifi\":\"%s\",\"version\":\"" VERSION "\"}",
        notice,IP2STR(&ip.ip),wifi_json);
    xSemaphoreGive(lock);
    if(len<0){
        free(json);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"State too large");
    }
    httpd_resp_set_type(r,"application/json");
    esp_err_t sent=httpd_resp_sendstr(r,json);
    free(json);
    return sent;
}
void app_main(void){
    ESP_LOGI("fan",VERSION " SCK%d MOSI%d MISO%d CS%d GDO0=%d GDO2=%d IR_TX=%d IR_RX=%d TX OFF",SCK,MOSI,MISO,CSN,GDO0,GDO2,IR_TX,IR_RX);
    provision();
    ESP_ERROR_CHECK(nvs_flash_init_partition("fan_cfg"));
    ESP_ERROR_CHECK(nvs_open_from_partition("fan_cfg","community",NVS_READWRITE,&store));
    size_t user_len=sizeof username;
    if(nvs_get_str(store,"user",username,&user_len)!=ESP_OK||!valid_username(username))strcpy(username,"admin");
    rebuild_auth();
    size_t layout_len=sizeof layout;
    if(!(nvs_get_blob(store,"layout",&layout,&layout_len)==ESP_OK&&
         layout_len==sizeof layout&&valid_layout(&layout))){
        layout=(Layout){.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1,.ir_gen=1};
        nvs_set_blob(store,"layout",&layout,sizeof layout);
        const char *old_keys[]={"profiles","switches","ir_meta"};
        for(unsigned i=0;i<sizeof old_keys/sizeof *old_keys;i++)nvs_erase_key(store,old_keys[i]);
        for(int i=0;i<32;i++){
            char k[16];snprintf(k,sizeof k,"ir%d",i);nvs_erase_key(store,k);
            snprintf(k,sizeof k,"tir%d",i);nvs_erase_key(store,k);
        }
        for(int i=1;i<=MAX_BUTTONS;i++){
            char k[16];snprintf(k,sizeof k,"irb%d",i);nvs_erase_key(store,k);
        }
        nvs_commit(store);
    }
    bool cleared_staging=false;
    for(int i=0;i<MAX_BUTTONS;i++){
        char k[16];snprintf(k,sizeof k,"tir%d",i);
        if(nvs_erase_key(store,k)==ESP_OK)cleared_staging=true;
    }
    if(cleared_staging)nvs_commit(store);
    lock=xSemaphoreCreateMutex();edges=xQueueCreate(EDGE_QUEUE_LEN,sizeof(Edge));
    capacity=MAXF;
    frames=heap_caps_calloc(capacity,sizeof(Frame),MALLOC_CAP_SPIRAM);
    // No PSRAM: keep a short ring of recent frames; only the last one is used for repeat detection.
    if(!frames){capacity=12;frames=heap_caps_calloc(capacity,sizeof(Frame),MALLOC_CAP_8BIT);}
    if(!frames){capacity=12;frames=calloc(capacity,sizeof(Frame));}
    if(!frames)capacity=0;
    gpio_set_level(IR_TX,IR_TX_ACTIVE_LOW?1:0);
    gpio_set_direction(IR_TX,GPIO_MODE_OUTPUT);
    gpio_set_direction(GDO0,GPIO_MODE_INPUT);gpio_set_direction(GDO2,GPIO_MODE_INPUT);
    ready=radio_init()&&tune();
    ESP_LOGI("fan","RX=%d part=%d rev=%d",ready,part,rev);
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(GDO2,edge,NULL));
    gpio_intr_disable(GDO2);gpio_set_intr_type(GDO2,GPIO_INTR_ANYEDGE);
    if(!lock)abort();
    if(!ir_capture_start())ESP_LOGW("fan","IR receiver unavailable; IR stays disabled");
    if(!edges||xTaskCreate(capture,"capture",4096,NULL,6,NULL)!=pdPASS){
        ESP_LOGE("fan","RF capture unavailable (out of memory); web and TX stay usable");
        capacity=0;
    }
    listen_background();
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();cfg.max_uri_handlers=9;cfg.stack_size=12288;cfg.lru_purge_enable=true;
    httpd_handle_t server;ESP_ERROR_CHECK(httpd_start(&server,&cfg));
    const char *paths[]={"/","/state","/backup","/action","/restore","/ota"};
    for(int i=0;i<6;i++){
        httpd_uri_t u={.uri=paths[i],.method=(i>=3)?HTTP_POST:HTTP_GET,.handler=handle};
        ESP_ERROR_CHECK(httpd_register_uri_handler(server,&u));
    }
    ESP_LOGI("fan","UART0: send K for setup key");
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0,256,0,0,NULL,0));
    int64_t next=0;
    int64_t next_rssi=0;
    for(;;){
        if(esp_timer_get_time()>=next_rssi){
            xSemaphoreTake(lock,portMAX_DELAY);
            if(ready&&!tx_hold_active)last_rssi=(int8_t)readreg(0x34)*5-740;
            xSemaphoreGive(lock);
            next_rssi=esp_timer_get_time()+250000;
        }
        uint8_t ch;
        if(uart_read_bytes(0,&ch,1,pdMS_TO_TICKS(250))==1&&ch=='K'){
            uart_write_bytes(0,"USER:",5);uart_write_bytes(0,username,strlen(username));
            uart_write_bytes(0,"\r\nKEY:",6);uart_write_bytes(0,key,strlen(key));uart_write_bytes(0,"\r\n",2);
        }
        if(configured&&!linked&&esp_timer_get_time()>next){
            esp_wifi_connect();tries++;next=esp_timer_get_time()+(10000000LL<<(tries<4?tries:3));
        }
    }
}
