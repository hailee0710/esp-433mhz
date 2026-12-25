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
#include "nvs.h"
extern const char ui[] asm("_binary_index_html_start");
static char auth[64]="Basic ",key[17];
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
    if(strcmp((char*)ap.ap.ssid,"VP-Fan-Setup")||strlen((char*)ap.ap.password)!=16){
        memset(&ap,0,sizeof ap);
        strcpy((char*)ap.ap.ssid,"VP-Fan-Setup");
        snprintf((char*)ap.ap.password,17,"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
        ap.ap.max_connection=3;ap.ap.authmode=WIFI_AUTH_WPA2_PSK;ap.ap.channel=1;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));
    }
    memcpy(key,ap.ap.password,16);
    char plain[32];size_t len;
    sprintf(plain,"admin:%s",key);
    ESP_ERROR_CHECK(mbedtls_base64_encode((unsigned char*)auth+6,58,&len,(unsigned char*)plain,strlen(plain)));
    esp_wifi_get_config(WIFI_IF_STA,&saved);configured=saved.sta.ssid[0]!=0;
    ESP_ERROR_CHECK(esp_wifi_start());
}
static nvs_handle_t store;
static bool save_profiles(const Profiles *next){
    if(!valid_profiles(next)||nvs_set_blob(store,"profiles",next,sizeof *next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    profiles=*next;
    cancel_learning();notice="Đã lưu trên ESP.";
    return true;
}
static bool save_switches(const Switches *next){
    if(!valid_switches(next)||nvs_set_blob(store,"switches",next,sizeof *next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    switches=*next;
    return true;
}
static IrFrame ir_tx_frame;
static bool load_ir_frame(int n,IrFrame *f){
    if(n<0||n>=IR_SLOTS||!ir_slots.slots[n].used)return false;
    f->n=ir_slots.slots[n].n;
    char key[16];snprintf(key,sizeof key,"ir%d",n);
    size_t len=(size_t)f->n*sizeof(uint32_t);
    if(nvs_get_blob(store,key,f->us,&len)!=ESP_OK ||
       len!=(size_t)f->n*sizeof(uint32_t))return false;
    return valid_ir_frame(f);
}
static bool save_ir_meta(const IrSlots *next){
    if(!valid_ir_slots(next) ||
       nvs_set_blob(store,"ir_meta",next,sizeof *next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    ir_slots=*next;
    return true;
}
static const char *save_ir_slot(void){
    if(ir_pending<0)return "Chưa có lệnh IR chờ lưu.";
    int n=ir_pending;
    if(!valid_ir_frame(&ir_frame))return "Tín hiệu IR không hợp lệ.";
    IrSlots next=ir_slots;
    next.slots[n].used=1;
    next.slots[n].n=ir_frame.n;
    char key[16];snprintf(key,sizeof key,"ir%d",n);
    if(!valid_ir_slots(&next) ||
       nvs_set_blob(store,key,ir_frame.us,(size_t)ir_frame.n*sizeof(uint32_t))!=ESP_OK ||
       nvs_set_blob(store,"ir_meta",&next,sizeof next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return "Không lưu được.";
    ir_slots=next;
    cancel_ir_learning();
    notice="Đã lưu lệnh IR trên ESP.";
    return "OK";
}
static bool clear_ir_slot(int n){
    IrSlots next=ir_slots;
    memset(&next.slots[n],0,sizeof next.slots[n]);
    if(!save_ir_meta(&next))return false;
    char key[16];snprintf(key,sizeof key,"ir%d",n);
    if(nvs_erase_key(store,key)==ESP_OK)nvs_commit(store);
    return true;
}
static const char *send_ir_command(int n){
    if(n<0||n>=IR_SLOTS)return "Sai nút.";
    if(learning>=0||pending_slot>=0||sw_learning>=0||sw_pending>=0||ir_learning>=0)
        return "Hãy hoàn tất học trước.";
    bool pending_here=ir_pending==n;
    if(ir_pending>=0 && !pending_here)return "Hãy hoàn tất học trước.";
    IrFrame *frame;
    if(pending_here){
        frame=&ir_frame;
    }else{
        if(!ir_slots.slots[n].used)return "Lệnh IR chưa học.";
        if(!load_ir_frame(n,&ir_tx_frame))return "Không đọc được lệnh IR.";
        frame=&ir_tx_frame;
    }
    if(!valid_ir_frame(frame))return "Lệnh IR không hợp lệ.";
    ir_rx_suspend();
    bool sent=emit_ir(frame);
    ir_rx_resume();
    if(!sent)return "Không phát được tín hiệu IR.";
    notice=pending_here?"Đã phát thử lệnh IR.":"Đã phát lệnh IR.";
    return "OK";
}
static int number(const char *s,int max){
    char *end;long n=strtol(s,&end,10);
    return *s&&!*end&&n>=0&&n<max?(int)n:-1;
}
static const char *action(char *body){
    Profiles next=profiles;
    if(!strcmp(body,"cancel")){
        cancel_learning();cancel_switch_learning();cancel_ir_learning();notice="Đã hủy.";return "OK";
    }
    if(!strcmp(body,"saveir"))return save_ir_slot();
    if(!strcmp(body,"save")){
        if(pending_slot<0)return "Chưa có nút chờ lưu.";
        next.codes[pending_slot]=pending_code;
        int f=pending_slot/9;
        if(!save_profiles(&next))return "Không lưu được.";
        fan_states[f]=(FanState)EMPTY_STATE;
        return "OK";
    }
    if(!strcmp(body,"savesw")){
        if(sw_pending<0)return "Chưa có nút chờ lưu.";
        Switches sw=switches;
        sw.slots[sw_pending]=(SwitchCode){.code=sw_pending_code,.unit=sw_pending_unit,
            .protocol=sw_pending_protocol,.bits=sw_pending_bits,.used=1};
        if(!save_switches(&sw))return "Không lưu được.";
        cancel_switch_learning();notice="Đã lưu công tắc trên ESP.";
        return "OK";
    }
    if(!strncmp(body,"learnsw_",8)){
        int n=number(body+8,MAX_SWITCHES);
        if(n<0)return "Sai nút.";
        if(!ready||!active||ioerr)return "Chưa thu được RF. Kiểm tra CC1101.";
        cancel_learning();
        cancel_ir_learning();
        begin_switch_learning(n,esp_timer_get_time());
        return "OK";
    }
    if(!strncmp(body,"learnir_",8)){
        int n=number(body+8,IR_SLOTS);
        if(n<0)return "Sai nút.";
        if(!ir_ready)return "Không thu được tín hiệu IR.";
        cancel_learning();cancel_switch_learning();
        begin_ir_learning(n,esp_timer_get_time());
        return "OK";
    }
    if(!strncmp(body,"clearir_",8)){
        int n=number(body+8,IR_SLOTS);
        if(n<0)return "Sai nút.";
        if(!clear_ir_slot(n))return "Lỗi lưu.";
        if(ir_pending==n||ir_learning==n)cancel_ir_learning();
        notice="Đã xóa lệnh IR.";return "OK";
    }
    if(!strncmp(body,"txir_",5)){
        int n=number(body+5,IR_SLOTS);
        return n<0?"Sai nút.":send_ir_command(n);
    }
    if(!strncmp(body,"cleansw_",8)){
        int n=number(body+8,MAX_SWITCHES);
        if(n<0)return "Sai nút.";
        Switches sw=switches;
        memset(&sw.slots[n],0,sizeof sw.slots[n]);
        if(!save_switches(&sw))return "Lỗi lưu.";
        if(sw_pending==n||sw_learning==n)cancel_switch_learning();
        notice="Đã xóa nút công tắc.";return "OK";
    }
    if(!strncmp(body,"txsw_",5)){
        int n=number(body+5,MAX_SWITCHES);
        return n<0?"Sai nút.":send_switch_command(n);
    }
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
        if(strlen(s)!=16||strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=16)
            return "Dùng 16 chữ hoặc số.";
        wifi_config_t ap={0};
        if(esp_wifi_get_config(WIFI_IF_AP,&ap)!=ESP_OK)return "Lỗi đọc AP.";
        strcpy((char*)ap.ap.password,s);
        if(esp_wifi_set_config(WIFI_IF_AP,&ap)!=ESP_OK)return "Lỗi lưu AP.";
        memcpy(key,s,16);
        char plain[32];size_t len;
        sprintf(plain,"admin:%s",key);
        mbedtls_base64_encode((unsigned char*)auth+6,58,&len,(unsigned char*)plain,strlen(plain));
        return "OK";
    }
    if(!strncmp(body,"name",4)&&(body[4]=='0'||body[4]=='1')&&body[5]==':'&&strlen(body+6)<=48){
        char *name=next.names[body[4]-'0'];
        memset(name,0,49);strcpy(name,body+6);
        return save_profiles(&next)?"OK":"Tên không hợp lệ.";
    }
    if(!strncmp(body,"nameir",6)){
        char *end;
        long n=strtol(body+6,&end,10);
        if(end==body+6||*end!=':'||n<0||n>=IR_SLOTS)return "Sai nút.";
        if(!ir_slots.slots[n].used)return "Lệnh IR chưa học.";
        IrSlots nextir=ir_slots;
        if(!set_ir_name(&nextir,(int)n,end+1))return "Tên không hợp lệ.";
        if(!save_ir_meta(&nextir))return "Lỗi lưu.";
        notice="Đã đặt tên lệnh IR.";return "OK";
    }
    char *sep=strchr(body,'_');
    if(!sep||!sep[1]||strlen(sep+1)>2||strspn(sep+1,"0123456789")!=strlen(sep+1))return "Sai lệnh.";
    int n=atoi(sep+1);if(n>=18)return "Sai nút.";
    if(!strncmp(body,"tx_",3))return send_fan_command(n);
    if(!strncmp(body,"learn_",6)){
        if(!ready||!active||ioerr)return "Chưa thu được RF. Kiểm tra CC1101.";
        cancel_switch_learning();
        cancel_ir_learning();
        begin_learning(n,esp_timer_get_time());return "OK";
    }
    if(!strncmp(body,"clear_",6)&&n<2){
        memset(next.codes+n*9,0,9*sizeof(uint32_t));
        if(!save_profiles(&next))return "Lỗi lưu.";
        fan_states[n]=(FanState)EMPTY_STATE;return "OK";
    }
    return "Lệnh không hợp lệ.";
}
static esp_err_t handle(httpd_req_t *r){
    char h[96],body[256]={0},out[2048];
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    if(httpd_req_get_hdr_value_str(r,"Authorization",h,sizeof h)!=ESP_OK||strcmp(h,auth)){
        httpd_resp_set_status(r,"401 Unauthorized");
        httpd_resp_set_hdr(r,"WWW-Authenticate","Basic realm=\"VP Community\"");
        return httpd_resp_sendstr(r,"admin");
    }
    if(!strcmp(r->uri,"/"))return httpd_resp_sendstr(r,ui);
    if(!strcmp(r->uri,"/ota"))return receive_ota(r);
    if(r->method==HTTP_POST){
        if(!httpd_req_get_hdr_value_len(r,"X-Fan")||!r->content_len||r->content_len>=sizeof body)return ESP_FAIL;
        for(size_t i=0;i<r->content_len;){
            int n=httpd_req_recv(r,body+i,r->content_len-i);
            if(n<=0)return ESP_FAIL;
            i+=n;
        }
    }
    xSemaphoreTake(lock,portMAX_DELAY);
    expire_learning(esp_timer_get_time());
    expire_switch_learning(esp_timer_get_time());
    expire_ir_learning(esp_timer_get_time());
    if(!strcmp(r->uri,"/backup")&&r->method==HTTP_GET){
        Profiles copy=profiles;
        xSemaphoreGive(lock);
        httpd_resp_set_type(r,"application/octet-stream");
        httpd_resp_set_hdr(r,"Content-Disposition","attachment; filename=vp-fans.vpf");
        return httpd_resp_send(r,(char*)&copy,sizeof copy);
    }
    if(r->method==HTTP_POST){
        const char *msg;
        if(!strcmp(r->uri,"/restore")){
            Profiles copy;
            memcpy(&copy,body,sizeof copy);
            msg=r->content_len==sizeof copy&&save_profiles(&copy)?"OK":"Tệp không hợp lệ.";
            if(!strcmp(msg,"OK"))for(int f=0;f<2;f++)fan_states[f]=(FanState)EMPTY_STATE;
        }else msg=action(body);
        xSemaphoreGive(lock);
        httpd_resp_set_type(r,"text/plain; charset=utf-8");
        if(strcmp(msg,"OK"))httpd_resp_set_status(r,"409 Conflict");
        return httpd_resp_sendstr(r,msg);
    }
    esp_netif_ip_info_t ip={0};
    esp_netif_get_ip_info(sta,&ip);
    unsigned mask=0;
    for(int i=0;i<18;i++)if(profiles.codes[i])mask|=1u<<i;
    FanState a=fan_states[0],b=fan_states[1];
    int len=snprintf(out,sizeof out,
        "{\"fan1_speed\":%d,\"fan1_light\":%d,\"fan1_source\":\"%s\",\"fan1_requested_speed\":%d,"
        "\"fan2_speed\":%d,\"fan2_light\":%d,\"fan2_source\":\"%s\",\"fan2_requested_speed\":%d,"
        "\"listening\":%s,\"names\":[\"%s\",\"%s\"],\"mask\":%u,\"learning\":%d,\"pending\":%d,"
        "\"sw_mask\":%u,\"sw_count\":%d,\"sw_learning\":%d,\"sw_pending\":%d,"
        "\"ir_mask\":%u,\"ir_count\":%d,\"ir_learning\":%d,\"ir_pending\":%d,\"ir_ready\":%s,\"ir_names\":[",
        a.speed,a.light,a.source,a.requested,b.speed,b.light,b.source,b.requested,
        active&&ready&&!ioerr?"true":"false",profiles.names[0],profiles.names[1],mask,learning,pending_slot,
        switch_mask(),MAX_SWITCHES,sw_learning,sw_pending,
        (unsigned)ir_mask(),IR_SLOTS,ir_learning,ir_pending,ir_ready?"true":"false");
    for(int i=0;i<IR_SLOTS && len>0 && (size_t)len<sizeof out;i++)
        len+=snprintf(out+len,sizeof out-(size_t)len,"%s\"%s\"",i?",":"",ir_slots.slots[i].name);
    if(len>0 && (size_t)len<sizeof out)
        snprintf(out+len,sizeof out-(size_t)len,
            "],\"notice\":\"%s\",\"ip\":\"" IPSTR "\",\"version\":\"" VERSION "\"}",
            notice,IP2STR(&ip.ip));
    xSemaphoreGive(lock);
    httpd_resp_set_type(r,"application/json");
    return httpd_resp_sendstr(r,out);
}
void app_main(void){
    ESP_LOGI("fan",VERSION " SCK%d MOSI%d MISO%d CS%d GDO0=%d GDO2=%d IR_TX=%d IR_RX=%d TX OFF",SCK,MOSI,MISO,CSN,GDO0,GDO2,IR_TX,IR_RX);
    provision();
    ESP_ERROR_CHECK(nvs_flash_init_partition("fan_cfg"));
    ESP_ERROR_CHECK(nvs_open_from_partition("fan_cfg","community",NVS_READWRITE,&store));
    Profiles p;size_t len=sizeof p;
    if(nvs_get_blob(store,"profiles",&p,&len)==ESP_OK&&len==sizeof p&&valid_profiles(&p))profiles=p;
    Switches sw;size_t swlen=sizeof sw;
    if(nvs_get_blob(store,"switches",&sw,&swlen)==ESP_OK&&swlen==sizeof sw&&valid_switches(&sw))switches=sw;
    IrSlots saved_ir;size_t ir_len=sizeof saved_ir;
    if(nvs_get_blob(store,"ir_meta",&saved_ir,&ir_len)==ESP_OK&&ir_len==sizeof saved_ir&&valid_ir_slots(&saved_ir))ir_slots=saved_ir;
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
        if (esp_timer_get_time() >= next_rssi) {
            xSemaphoreTake(lock,portMAX_DELAY);
            if (ready) last_rssi=(int8_t)readreg(0x34)*5-740;
            xSemaphoreGive(lock);
            next_rssi=esp_timer_get_time()+250000;
        }
        uint8_t ch;
        if(uart_read_bytes(0,&ch,1,pdMS_TO_TICKS(250))==1&&ch=='K'){
            uart_write_bytes(0,key,16);uart_write_bytes(0,"\r\n",2);
        }
        if(configured&&!linked&&esp_timer_get_time()>next){
            esp_wifi_connect();tries++;next=esp_timer_get_time()+(10000000LL<<(tries<4?tries:3));
        }
    }
}
