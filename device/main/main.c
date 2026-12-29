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
#include "nvs.h"
#include <stdarg.h>
#include <stdlib.h>
extern const char ui[] asm("_binary_index_html_start");
static char auth[64]="Basic ",key[17];
static int tries;
static volatile bool linked,configured,restoring,backing_up;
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
    int bi=layout_find_button_by_slot(&layout,DEV_IR,(uint8_t)n);
    if(bi>=0){
        memset(next.slots[n].name,0,IR_NAME_LEN);
        strncpy(next.slots[n].name,layout.buttons[bi].name,IR_NAME_LEN-1);
    }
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
static const char *const fan_button_labels[FAN_ROLES]={
    "Tắt quạt","Số 1","Số 2","Số 3","Số 4","Số 5","Số 6","Tắt tất cả","Đảo đèn"
};
static void cancel_all_learning(void){
    cancel_learning();cancel_switch_learning();cancel_ir_learning();
}
static bool save_layout(const Layout *next){
    if(!valid_layout(next)||nvs_set_blob(store,"layout",next,sizeof *next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    layout=*next;
    return true;
}
static bool sync_fan_profile_name(int fan,const char *name){
    Profiles next=profiles;
    memset(next.names[fan],0,49);
    strncpy(next.names[fan],name,48);
    if(!valid_profiles(&next))return false;
    if(nvs_set_blob(store,"profiles",&next,sizeof next)!=ESP_OK ||
       nvs_commit(store)!=ESP_OK)return false;
    profiles=next;
    return true;
}
static void fit_layout_name(char dst[LAYOUT_NAME_LEN],const char *src,const char *fallback){
    if(src && src[0] && valid_layout_name(src)){
        memset(dst,0,LAYOUT_NAME_LEN);
        strcpy(dst,src);
        return;
    }
    size_t n=src?strlen(src):0;
    if(!src || !n){
        memset(dst,0,LAYOUT_NAME_LEN);
        strncpy(dst,fallback,LAYOUT_NAME_LEN-1);
        return;
    }
    if(n>LAYOUT_NAME_LEN-1){
        n=LAYOUT_NAME_LEN-1;
        while(n>0 && ((unsigned char)src[n]&0xC0)==0x80)n--;
    }
    memset(dst,0,LAYOUT_NAME_LEN);
    memcpy(dst,src,n);
    if(!valid_layout_name(dst)){
        memset(dst,0,LAYOUT_NAME_LEN);
        strncpy(dst,fallback,LAYOUT_NAME_LEN-1);
    }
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
static void migrate_layout(void){
    Layout *next=malloc(sizeof *next);
    if(!next)return;
    memset(next,0,sizeof *next);
    next->magic=LAYOUT_MAGIC;
    next->next_dev=1;
    next->next_btn=1;
    bool changed=false;
    for(int f=0;f<2;f++){
        bool used=false;
        for(int r=0;r<FAN_ROLES;r++)if(profiles.codes[f*FAN_ROLES+r]){used=true;break;}
        if(!used)continue;
        int di=free_device_slot(next);
        if(di<0)break;
        LayoutDevice *d=&next->devices[di];
        d->id=layout_alloc_id(next,true);
        if(!d->id)goto done;
        d->type=DEV_FAN;d->fan=(uint8_t)f;
        char fallback[16];snprintf(fallback,sizeof fallback,"Quạt %d",f+1);
        fit_layout_name(d->name,profiles.names[f],fallback);
        changed=true;
        for(int r=0;r<FAN_ROLES;r++){
            if(!profiles.codes[f*FAN_ROLES+r])continue;
            int bi=free_button_slot(next);
            if(bi<0)break;
            LayoutButton *b=&next->buttons[bi];
            b->id=layout_alloc_id(next,false);
            if(!b->id)goto done;
            b->dev=(uint8_t)di;b->slot=(uint8_t)r;
            strncpy(b->name,fan_button_labels[r],LAYOUT_NAME_LEN-1);
        }
    }
    bool sw_any=false;
    for(int s=0;s<MAX_SWITCHES;s++)if(switches.slots[s].used){sw_any=true;break;}
    if(sw_any){
        int di=free_device_slot(next);
        if(di>=0){
            LayoutDevice *d=&next->devices[di];
            d->id=layout_alloc_id(next,true);
            if(!d->id)goto done;
            d->type=DEV_SWITCH;
            strcpy(d->name,"Công tắc 433 MHz");
            changed=true;
            for(int s=0;s<MAX_SWITCHES;s++){
                if(!switches.slots[s].used)continue;
                int bi=free_button_slot(next);
                if(bi<0)break;
                LayoutButton *b=&next->buttons[bi];
                b->id=layout_alloc_id(next,false);
                if(!b->id)goto done;
                b->dev=(uint8_t)di;b->slot=(uint8_t)s;
                char fallback[16];snprintf(fallback,sizeof fallback,"Nút %d",s+1);
                fit_layout_name(b->name,fallback,fallback);
            }
        }
    }
    bool ir_any=false;
    for(int s=0;s<IR_SLOTS;s++)if(ir_slots.slots[s].used){ir_any=true;break;}
    if(ir_any){
        int di=free_device_slot(next);
        if(di>=0){
            LayoutDevice *d=&next->devices[di];
            d->id=layout_alloc_id(next,true);
            if(!d->id)goto done;
            d->type=DEV_IR;
            strcpy(d->name,"Hồng ngoại");
            changed=true;
            for(int s=0;s<IR_SLOTS;s++){
                if(!ir_slots.slots[s].used)continue;
                int bi=free_button_slot(next);
                if(bi<0)break;
                LayoutButton *b=&next->buttons[bi];
                b->id=layout_alloc_id(next,false);
                if(!b->id)goto done;
                b->dev=(uint8_t)di;b->slot=(uint8_t)s;
                char fallback[16];snprintf(fallback,sizeof fallback,"Lệnh %d",s+1);
                fit_layout_name(b->name,ir_slots.slots[s].name,fallback);
            }
        }
    }
    if(changed && valid_layout(next)){
        if(nvs_set_blob(store,"layout",next,sizeof *next)==ESP_OK)nvs_commit(store);
        layout=*next;
    }
done:
    free(next);
}
static void sync_layout_with_profiles(void){
    Layout next=layout;
    bool changed=false;
    for(int f=0;f<2;f++){
        bool used=false;
        for(int r=0;r<FAN_ROLES;r++)if(profiles.codes[f*FAN_ROLES+r]){used=true;break;}
        int di=-1;
        for(int i=0;i<MAX_DEVICES;i++)
            if(next.devices[i].id && next.devices[i].type==DEV_FAN && next.devices[i].fan==f){
                di=i;break;
            }
        if(!used && di<0)continue;
        char fallback[16];snprintf(fallback,sizeof fallback,"Quạt %d",f+1);
        char fitted[LAYOUT_NAME_LEN];
        fit_layout_name(fitted,profiles.names[f],fallback);
        if(di<0){
            di=free_device_slot(&next);
            if(di<0)continue;
            LayoutDevice *d=&next.devices[di];
            memset(d,0,sizeof *d);
            d->id=layout_alloc_id(&next,true);
            if(!d->id)continue;
            d->type=DEV_FAN;d->fan=(uint8_t)f;
            strcpy(d->name,fitted);
            changed=true;
        }else if(strcmp(next.devices[di].name,fitted)){
            memset(next.devices[di].name,0,LAYOUT_NAME_LEN);
            strcpy(next.devices[di].name,fitted);
            changed=true;
        }
        for(int r=0;r<FAN_ROLES;r++){
            if(!profiles.codes[f*FAN_ROLES+r])continue;
            bool exists=false;
            for(int i=0;i<MAX_BUTTONS;i++)
                if(next.buttons[i].id && next.buttons[i].dev==di && next.buttons[i].slot==r){
                    exists=true;break;
                }
            if(exists)continue;
            int bi=free_button_slot(&next);
            if(bi<0)break;
            LayoutButton *b=&next.buttons[bi];
            memset(b,0,sizeof *b);
            b->id=layout_alloc_id(&next,false);
            if(!b->id)break;
            b->dev=(uint8_t)di;b->slot=(uint8_t)r;
            strncpy(b->name,fan_button_labels[r],LAYOUT_NAME_LEN-1);
            changed=true;
        }
    }
    if(changed && valid_layout(&next)){
        if(nvs_set_blob(store,"layout",&next,sizeof next)==ESP_OK)nvs_commit(store);
        layout=next;
    }
}
static const char *add_device_action(const char *p){
    const char *colon=strchr(p,':');
    if(!colon)return "Sai lệnh.";
    size_t tlen=(size_t)(colon-p);
    int type=-1;
    if(tlen==3 && !strncmp(p,"fan",3))type=DEV_FAN;
    else if(tlen==6 && !strncmp(p,"switch",6))type=DEV_SWITCH;
    else if(tlen==2 && !strncmp(p,"ir",2))type=DEV_IR;
    else return "Loại điều khiển không hợp lệ.";
    const char *name=colon+1;
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    int slot=free_device_slot(&layout);
    if(slot<0)return "Đã đủ thiết bị.";
    uint8_t fan=0;
    if(type==DEV_FAN){
        if(!layout_fan_used(&layout,0,-1))fan=0;
        else if(!layout_fan_used(&layout,1,-1))fan=1;
        else return "Đã đủ 2 quạt.";
    }
    Layout next=layout;
    LayoutDevice *d=&next.devices[slot];
    memset(d,0,sizeof *d);
    d->id=layout_alloc_id(&next,true);
    if(!d->id)return "Đã hết ID thiết bị.";
    d->type=(uint8_t)type;d->fan=fan;
    strcpy(d->name,name);
    if(!save_layout(&next))return "Không lưu được.";
    if(type==DEV_FAN && !sync_fan_profile_name(fan,name))return "Không lưu được tên quạt.";
    notice="Đã thêm thiết bị.";
    return "OK";
}
static const char *add_button_action(const char *p,bool fan_form){
    uint16_t devid;
    const char *name;
    int role=-1;
    if(fan_form){
        char *end;
        long value=strtol(p,&end,10);
        if(end==p||value<=0||value>65535||*end!=':')return "Sai lệnh.";
        devid=(uint16_t)value;
        const char *rp=end+1;
        long r=strtol(rp,&end,10);
        if(end==rp||*end!=':'||r<0||r>=FAN_ROLES)return "Sai nút.";
        role=(int)r;name=end+1;
    }else{
        if(!parse_id(p,&devid,&name))return "Sai lệnh.";
    }
    int di=layout_find_device(&layout,devid);
    if(di<0)return "Không tìm thấy thiết bị.";
    const LayoutDevice *d=&layout.devices[di];
    if(!valid_layout_name(name))return "Tên không hợp lệ (tối đa 32 byte).";
    if(fan_form){
        if(d->type!=DEV_FAN)return "Thiết bị không phải quạt.";
        for(int i=0;i<MAX_BUTTONS;i++){
            const LayoutButton *b=&layout.buttons[i];
            if(b->id && b->dev==di && b->slot==role)return "Nút này đã có.";
        }
    }else{
        if(d->type==DEV_FAN)return "Thiết bị quạt cần chọn chức năng.";
        if(d->type!=DEV_SWITCH && d->type!=DEV_IR)return "Loại thiết bị không hợp lệ.";
    }
    int slot=role;
    if(!fan_form){
        if(d->type==DEV_SWITCH){
            slot=-1;
            for(int s=0;s<MAX_SWITCHES;s++){
                if(!layout_slot_used(&layout,DEV_SWITCH,s) && !switches.slots[s].used){
                    slot=s;break;
                }
            }
            if(slot<0)return "Đã đủ 8 nút công tắc.";
        }else{
            slot=-1;
            for(int s=0;s<IR_SLOTS;s++){
                if(!layout_slot_used(&layout,DEV_IR,s) && !ir_slots.slots[s].used){
                    slot=s;break;
                }
            }
            if(slot<0)return "Đã đủ 32 lệnh hồng ngoại.";
        }
    }
    int bi=free_button_slot(&layout);
    if(bi<0)return "Đã đủ nút.";
    Layout next=layout;
    LayoutButton *b=&next.buttons[bi];
    memset(b,0,sizeof *b);
    b->id=layout_alloc_id(&next,false);
    if(!b->id)return "Đã hết ID nút.";
    b->dev=(uint8_t)di;b->slot=(uint8_t)slot;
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
    if(next.devices[di].type==DEV_FAN && !sync_fan_profile_name(next.devices[di].fan,name))
        return "Không lưu được tên quạt.";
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
    const LayoutButton *b=&next.buttons[bi];
    if(b->dev<MAX_DEVICES && next.devices[b->dev].id &&
       next.devices[b->dev].type==DEV_IR && ir_slots.slots[b->slot].used){
        IrSlots nextir=ir_slots;
        memset(nextir.slots[b->slot].name,0,IR_NAME_LEN);
        strncpy(nextir.slots[b->slot].name,name,IR_NAME_LEN-1);
        if(!save_ir_meta(&nextir))return "Không lưu được tên IR.";
    }
    notice="Đã đổi tên nút.";
    return "OK";
}
static const char *delete_device_action(const char *p){
    uint16_t id;
    if(!parse_id(p,&id,NULL))return "Sai lệnh.";
    int di=layout_find_device(&layout,id);
    if(di<0)return "Không tìm thấy thiết bị.";
    const LayoutDevice d=layout.devices[di];
    cancel_all_learning();
    if(d.type==DEV_FAN){
        Profiles next=profiles;
        memset(next.codes+d.fan*FAN_ROLES,0,FAN_ROLES*sizeof(uint32_t));
        memset(next.names[d.fan],0,49);
        snprintf(next.names[d.fan],49,"Quạt %d",d.fan+1);
        if(!save_profiles(&next))return "Không lưu được.";
    }else if(d.type==DEV_SWITCH){
        Switches next=switches;
        for(int i=0;i<MAX_BUTTONS;i++){
            const LayoutButton *b=&layout.buttons[i];
            if(b->id && b->dev==di)memset(&next.slots[b->slot],0,sizeof next.slots[b->slot]);
        }
        if(!save_switches(&next))return "Không lưu được.";
    }else if(d.type==DEV_IR){
        IrSlots next=ir_slots;
        for(int i=0;i<MAX_BUTTONS;i++){
            const LayoutButton *b=&layout.buttons[i];
            if(b->id && b->dev==di)memset(&next.slots[b->slot],0,sizeof next.slots[b->slot]);
        }
        if(!save_ir_meta(&next))return "Không lưu được.";
        bool erased=false;
        for(int i=0;i<MAX_BUTTONS;i++){
            const LayoutButton *b=&layout.buttons[i];
            if(!b->id || b->dev!=di)continue;
            char key[16];snprintf(key,sizeof key,"ir%d",b->slot);
            if(nvs_erase_key(store,key)==ESP_OK)erased=true;
        }
        if(erased)nvs_commit(store);
    }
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
    if(b.dev>=MAX_DEVICES || !layout.devices[b.dev].id)return "Dữ liệu không hợp lệ.";
    const LayoutDevice d=layout.devices[b.dev];
    cancel_all_learning();
    if(d.type==DEV_FAN){
        Profiles next=profiles;
        next.codes[d.fan*FAN_ROLES+b.slot]=0;
        if(!save_profiles(&next))return "Không lưu được.";
    }else if(d.type==DEV_SWITCH){
        Switches next=switches;
        memset(&next.slots[b.slot],0,sizeof next.slots[b.slot]);
        if(!save_switches(&next))return "Không lưu được.";
    }else if(d.type==DEV_IR){
        if(!clear_ir_slot(b.slot))return "Không lưu được.";
    }else return "Loại thiết bị không hợp lệ.";
    Layout next=layout;
    next.buttons[bi].id=0;
    layout_compact(&next);
    if(!save_layout(&next))return "Không lưu được.";
    notice="Đã xóa nút.";
    return "OK";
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
static const char *action(char *body){
    if(restoring)return "Đang khôi phục bản sao.";
    if(backing_up)return "Đang tạo bản sao.";
    if(!strncmp(body,"adddev:",7))return add_device_action(body+7);
    if(!strncmp(body,"addbtnfan:",10))return add_button_action(body+10,true);
    if(!strncmp(body,"addbtn:",7))return add_button_action(body+7,false);
    if(!strncmp(body,"namedev:",8))return rename_device_action(body+8);
    if(!strncmp(body,"namebtn:",8))return rename_button_action(body+8);
    if(!strncmp(body,"deldev:",7))return delete_device_action(body+7);
    if(!strncmp(body,"delbtn:",7))return delete_button_action(body+7);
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
        int fan=body[4]-'0';
        char *name=next.names[fan];
        memset(name,0,49);strcpy(name,body+6);
        if(!save_profiles(&next))return "Tên không hợp lệ.";
        if(valid_layout_name(body+6)){
            for(int i=0;i<MAX_DEVICES;i++){
                if(layout.devices[i].id && layout.devices[i].type==DEV_FAN &&
                   layout.devices[i].fan==fan){
                    Layout nextl=layout;
                    memset(nextl.devices[i].name,0,LAYOUT_NAME_LEN);
                    strcpy(nextl.devices[i].name,body+6);
                    save_layout(&nextl);
                    break;
                }
            }
        }
        return "OK";
    }
    if(!strncmp(body,"nameir",6)){
        char *end;
        long n=strtol(body+6,&end,10);
        if(end==body+6||*end!=':'||n<0||n>=IR_SLOTS)return "Sai nút.";
        if(!ir_slots.slots[n].used)return "Lệnh IR chưa học.";
        IrSlots nextir=ir_slots;
        if(!set_ir_name(&nextir,(int)n,end+1))return "Tên không hợp lệ.";
        if(!save_ir_meta(&nextir))return "Lỗi lưu.";
        int bi=layout_find_button_by_slot(&layout,DEV_IR,(uint8_t)n);
        if(bi>=0 && strcmp(layout.buttons[bi].name,end+1)){
            Layout nextl=layout;
            memset(nextl.buttons[bi].name,0,LAYOUT_NAME_LEN);
            strncpy(nextl.buttons[bi].name,end+1,LAYOUT_NAME_LEN-1);
            save_layout(&nextl);
        }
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
#define BACKUP_MAGIC 0x53474232u  // "SGB2"
#define BACKUP_VERSION 2
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t frames;
    uint32_t total_size;
    uint32_t profiles_size;
    uint32_t switches_size;
    uint32_t ir_meta_size;
    uint32_t layout_size;
    uint32_t reserved;
} BackupHeader;
typedef struct {
    uint16_t slot;
    uint16_t n;
} BackupFrame;
typedef struct {
    Profiles p;
    Switches sw;
    IrSlots ir;
    Layout l;
} BackupMeta;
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
static void erase_restore_staging_locked(void){
    for(int i=0;i<IR_SLOTS;i++){
        char key[16];snprintf(key,sizeof key,"tir%d",i);
        nvs_erase_key(store,key);
    }
}
static void finish_restoring(void){
    xSemaphoreTake(lock,portMAX_DELAY);
    restoring=false;
    xSemaphoreGive(lock);
}
static bool backup_read_frame(const IrSlots *slots,int slot,IrFrame *frame){
    if(slot<0 || slot>=IR_SLOTS || !slots->slots[slot].used)return false;
    uint16_t n=slots->slots[slot].n;
    if(n<IR_MIN_PULSES || n>IR_MAX_PULSES)return false;
    size_t len=(size_t)n*sizeof(uint32_t);
    char key[16];snprintf(key,sizeof key,"ir%d",slot);
    bool ok=false;
    xSemaphoreTake(lock,portMAX_DELAY);
    if(nvs_get_blob(store,key,frame->us,&len)==ESP_OK && len==(size_t)n*sizeof(uint32_t)){
        frame->n=n;
        ok=valid_ir_frame(frame);
    }
    xSemaphoreGive(lock);
    return ok;
}
static esp_err_t send_backup(httpd_req_t *r){
    xSemaphoreTake(lock,portMAX_DELAY);
    if(restoring){
        xSemaphoreGive(lock);
        return restore_error(r,"Đang khôi phục bản sao.");
    }
    backing_up=true;
    BackupMeta *meta=malloc(sizeof *meta);
    IrFrame *frame=malloc(sizeof *frame);
    if(!meta || !frame){
        backing_up=false;
        xSemaphoreGive(lock);
        free(meta);free(frame);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Out of memory");
    }
    meta->p=profiles;
    meta->sw=switches;
    meta->ir=ir_slots;
    meta->l=layout;
    xSemaphoreGive(lock);
    uint32_t total=(uint32_t)(sizeof(BackupHeader)+sizeof(Profiles)+sizeof(Switches)+
        sizeof(IrSlots)+sizeof(Layout));
    uint16_t frames=0;
    bool valid=true;
    for(int i=0;i<IR_SLOTS;i++){
        if(!meta->ir.slots[i].used)continue;
        if(!backup_read_frame(&meta->ir,i,frame)){valid=false;break;}
        total+=sizeof(BackupFrame)+(uint32_t)meta->ir.slots[i].n*sizeof(uint32_t);
        frames++;
    }
    if(!valid){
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
    hdr.profiles_size=(uint32_t)sizeof(Profiles);
    hdr.switches_size=(uint32_t)sizeof(Switches);
    hdr.ir_meta_size=(uint32_t)sizeof(IrSlots);
    hdr.layout_size=(uint32_t)sizeof(Layout);
    httpd_resp_set_type(r,"application/octet-stream");
    httpd_resp_set_hdr(r,"Content-Disposition","attachment; filename=fans.vpf");
    bool ok=httpd_resp_send_chunk(r,(const char*)&hdr,sizeof hdr)==ESP_OK;
    if(ok)ok=httpd_resp_send_chunk(r,(const char*)&meta->p,sizeof meta->p)==ESP_OK;
    if(ok)ok=httpd_resp_send_chunk(r,(const char*)&meta->sw,sizeof meta->sw)==ESP_OK;
    if(ok)ok=httpd_resp_send_chunk(r,(const char*)&meta->ir,sizeof meta->ir)==ESP_OK;
    if(ok)ok=httpd_resp_send_chunk(r,(const char*)&meta->l,sizeof meta->l)==ESP_OK;
    for(int i=0;i<IR_SLOTS && ok;i++){
        if(!meta->ir.slots[i].used)continue;
        if(!backup_read_frame(&meta->ir,i,frame)){ok=false;break;}
        BackupFrame info={(uint16_t)i,meta->ir.slots[i].n};
        ok=httpd_resp_send_chunk(r,(const char*)&info,sizeof info)==ESP_OK;
        if(ok)ok=httpd_resp_send_chunk(r,(const char*)frame->us,
            (size_t)frame->n*sizeof(uint32_t))==ESP_OK;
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
    if(!r->content_len || r->content_len>262144)
        return restore_error(r,"Tệp sao lưu không hợp lệ.");
    xSemaphoreTake(lock,portMAX_DELAY);
    if(restoring || backing_up){
        xSemaphoreGive(lock);
        return restore_error(r,"Đang bận, thử lại sau.");
    }
    restoring=true;
    erase_restore_staging_locked();
    nvs_commit(store);
    xSemaphoreGive(lock);
    uint32_t magic=0;
    if(!read_exact(r,&magic,sizeof magic)){
        finish_restoring();
        return restore_error(r,"Tệp sao lưu không đủ dữ liệu.");
    }
    if(magic!=BACKUP_MAGIC){
        if(r->content_len!=sizeof(Profiles)){
            finish_restoring();
            return restore_error(r,"Tệp sao lưu không hợp lệ.");
        }
        Profiles *old=malloc(sizeof *old);
        if(!old){
            finish_restoring();
            return restore_error(r,"Thiếu bộ nhớ.");
        }
        memcpy(old,&magic,sizeof magic);
        bool ok=read_exact(r,(char*)old+sizeof magic,sizeof(Profiles)-sizeof magic)&&
            valid_profiles(old);
        if(ok){
            xSemaphoreTake(lock,portMAX_DELAY);
            ok=save_profiles(old);
            if(ok){
                sync_layout_with_profiles();
                for(int f=0;f<2;f++)fan_states[f]=(FanState)EMPTY_STATE;
            }
            xSemaphoreGive(lock);
        }
        free(old);
        finish_restoring();
        if(!ok)return restore_error(r,"Tệp sao lưu không hợp lệ.");
        return httpd_resp_sendstr(r,"OK");
    }
    typedef struct {
        Profiles p;
        Switches sw;
        IrSlots ir;
        Layout layout_next;
        IrFrame frame;
    } RestoreBuf;
    RestoreBuf *buf=malloc(sizeof *buf);
    if(!buf){
        finish_restoring();
        return restore_error(r,"Thiếu bộ nhớ.");
    }
    BackupHeader hdr;
    memcpy(&hdr,&magic,sizeof magic);
    bool ok=read_exact(r,(char*)&hdr+sizeof magic,sizeof(BackupHeader)-sizeof magic);
    if(ok){
        ok=hdr.version==BACKUP_VERSION && hdr.total_size==r->content_len &&
            hdr.profiles_size==sizeof(Profiles) && hdr.switches_size==sizeof(Switches) &&
            hdr.ir_meta_size==sizeof(IrSlots) && hdr.layout_size==sizeof(Layout) &&
            hdr.frames<=IR_SLOTS;
    }
    if(ok){
        ok=read_exact(r,&buf->p,sizeof buf->p) &&
            read_exact(r,&buf->sw,sizeof buf->sw) &&
            read_exact(r,&buf->ir,sizeof buf->ir) &&
            read_exact(r,&buf->layout_next,sizeof buf->layout_next) &&
            valid_profiles(&buf->p) && valid_switches(&buf->sw) &&
            valid_ir_slots(&buf->ir) && valid_layout(&buf->layout_next);
    }
    uint32_t consumed=0;
    bool seen[IR_SLOTS]={false};
    uint16_t frames_read=0;
    if(ok){
        consumed=(uint32_t)(sizeof(BackupHeader)+sizeof(Profiles)+sizeof(Switches)+
            sizeof(IrSlots)+sizeof(Layout));
        for(;frames_read<hdr.frames && ok;frames_read++){
            BackupFrame info;
            if(!read_exact(r,&info,sizeof info)){ok=false;break;}
            if(info.slot>=IR_SLOTS || info.n<IR_MIN_PULSES || info.n>IR_MAX_PULSES ||
               seen[info.slot] || !buf->ir.slots[info.slot].used ||
               buf->ir.slots[info.slot].n!=info.n){ok=false;break;}
            seen[info.slot]=true;
            if(!read_exact(r,buf->frame.us,(size_t)info.n*sizeof(uint32_t))){ok=false;break;}
            buf->frame.n=info.n;
            if(!valid_ir_frame(&buf->frame)){ok=false;break;}
            char key[16];snprintf(key,sizeof key,"tir%d",info.slot);
            xSemaphoreTake(lock,portMAX_DELAY);
            bool staged=nvs_set_blob(store,key,buf->frame.us,
                (size_t)info.n*sizeof(uint32_t))==ESP_OK;
            xSemaphoreGive(lock);
            if(!staged){ok=false;break;}
            consumed+=sizeof(BackupFrame)+(uint32_t)info.n*sizeof(uint32_t);
        }
        if(ok){
            if(consumed!=hdr.total_size || frames_read!=hdr.frames)ok=false;
            for(int i=0;i<IR_SLOTS && ok;i++)
                if(buf->ir.slots[i].used!=seen[i])ok=false;
        }
    }
    if(ok){
        xSemaphoreTake(lock,portMAX_DELAY);
        if(nvs_commit(store)!=ESP_OK)ok=false;
        xSemaphoreGive(lock);
    }
    if(ok){
        xSemaphoreTake(lock,portMAX_DELAY);
        bool promoted=true;
        for(int i=0;i<IR_SLOTS && promoted;i++){
            char key[16];snprintf(key,sizeof key,"ir%d",i);
            if(!buf->ir.slots[i].used){
                nvs_erase_key(store,key);
                continue;
            }
            uint16_t n=buf->ir.slots[i].n;
            size_t len=(size_t)n*sizeof(uint32_t);
            char skey[16];snprintf(skey,sizeof skey,"tir%d",i);
            size_t slen=len;
            if(nvs_get_blob(store,skey,buf->frame.us,&slen)!=ESP_OK ||
               slen!=len){promoted=false;break;}
            buf->frame.n=n;
            if(!valid_ir_frame(&buf->frame) ||
               nvs_set_blob(store,key,buf->frame.us,len)!=ESP_OK){
                promoted=false;break;
            }
        }
        if(promoted){
            if(nvs_set_blob(store,"profiles",&buf->p,sizeof buf->p)!=ESP_OK ||
               nvs_set_blob(store,"switches",&buf->sw,sizeof buf->sw)!=ESP_OK ||
               nvs_set_blob(store,"ir_meta",&buf->ir,sizeof buf->ir)!=ESP_OK ||
               nvs_set_blob(store,"layout",&buf->layout_next,sizeof buf->layout_next)!=ESP_OK ||
               nvs_commit(store)!=ESP_OK)promoted=false;
        }
        if(promoted){
            profiles=buf->p;
            switches=buf->sw;
            ir_slots=buf->ir;
            layout=buf->layout_next;
            cancel_all_learning();
            for(int f=0;f<2;f++)fan_states[f]=(FanState)EMPTY_STATE;
            notice="Đã khôi phục bản sao.";
        }
        erase_restore_staging_locked();
        nvs_commit(store);
        xSemaphoreGive(lock);
        ok=promoted;
    }else{
        xSemaphoreTake(lock,portMAX_DELAY);
        erase_restore_staging_locked();
        nvs_commit(store);
        xSemaphoreGive(lock);
    }
    free(buf);
    finish_restoring();
    if(!ok)return restore_error(r,"Tệp sao lưu không hợp lệ hoặc lỗi lưu.");
    return httpd_resp_sendstr(r,"OK");
}
static esp_err_t handle(httpd_req_t *r){
    char h[96],body[256]={0};
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    if(httpd_req_get_hdr_value_str(r,"Authorization",h,sizeof h)!=ESP_OK||strcmp(h,auth)){
        httpd_resp_set_status(r,"401 Unauthorized");
        httpd_resp_set_hdr(r,"WWW-Authenticate","Basic realm=\"Device\"");
        return httpd_resp_sendstr(r,"admin");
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
    expire_learning(esp_timer_get_time());
    expire_switch_learning(esp_timer_get_time());
    expire_ir_learning(esp_timer_get_time());
    if(r->method==HTTP_POST){
        const char *msg=action(body);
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
    char *json=malloc(16384);
    if(!json){
        xSemaphoreGive(lock);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Out of memory");
    }
    int len=0;
    json_append(json,16384,&len,
        "{\"fan1_speed\":%d,\"fan1_light\":%d,\"fan1_source\":\"%s\",\"fan1_requested_speed\":%d,"
        "\"fan2_speed\":%d,\"fan2_light\":%d,\"fan2_source\":\"%s\",\"fan2_requested_speed\":%d,"
        "\"listening\":%s,\"names\":[\"%s\",\"%s\"],\"mask\":%u,\"learning\":%d,\"pending\":%d,"
        "\"sw_mask\":%u,\"sw_count\":%d,\"sw_learning\":%d,\"sw_pending\":%d,"
        "\"ir_mask\":%u,\"ir_count\":%d,\"ir_learning\":%d,\"ir_pending\":%d,\"ir_ready\":%s,\"ir_names\":[",
        a.speed,a.light,a.source,a.requested,b.speed,b.light,b.source,b.requested,
        active&&ready&&!ioerr?"true":"false",profiles.names[0],profiles.names[1],mask,learning,pending_slot,
        switch_mask(),MAX_SWITCHES,sw_learning,sw_pending,
        (unsigned)ir_mask(),IR_SLOTS,ir_learning,ir_pending,ir_ready?"true":"false");
    for(int i=0;i<IR_SLOTS;i++)
        json_append(json,16384,&len,"%s\"%s\"",i?",":"",ir_slots.slots[i].name);
    json_append(json,16384,&len,"],\"devices\":[");
    bool first_dev=true;
    for(int i=0;i<MAX_DEVICES;i++){
        const LayoutDevice *d=&layout.devices[i];
        if(!d->id)continue;
        const char *type=d->type==DEV_FAN?"fan":d->type==DEV_SWITCH?"switch":"ir";
        json_append(json,16384,&len,
            "%s{\"id\":%u,\"name\":\"%s\",\"type\":\"%s\",\"fan\":%d,\"buttons\":[",
            first_dev?"":",",(unsigned)d->id,d->name,type,d->type==DEV_FAN?d->fan:0);
        first_dev=false;
        bool first_btn=true;
        for(int j=0;j<MAX_BUTTONS;j++){
            const LayoutButton *btn=&layout.buttons[j];
            if(!btn->id || btn->dev!=i)continue;
            int slot=0,role=-1;
            bool learned=false;
            if(d->type==DEV_FAN){
                role=btn->slot;
                slot=d->fan*FAN_ROLES+role;
                learned=profiles.codes[slot]!=0;
            }else if(d->type==DEV_SWITCH){
                slot=btn->slot;
                learned=slot<MAX_SWITCHES && switches.slots[slot].used;
            }else if(d->type==DEV_IR){
                slot=btn->slot;
                learned=slot<IR_SLOTS && ir_slots.slots[slot].used;
            }
            if(d->type==DEV_FAN)
                json_append(json,16384,&len,
                    "%s{\"id\":%u,\"name\":\"%s\",\"slot\":%d,\"role\":%d,\"learned\":%s}",
                    first_btn?"":",",(unsigned)btn->id,btn->name,slot,role,learned?"true":"false");
            else
                json_append(json,16384,&len,
                    "%s{\"id\":%u,\"name\":\"%s\",\"slot\":%d,\"learned\":%s}",
                    first_btn?"":",",(unsigned)btn->id,btn->name,slot,learned?"true":"false");
            first_btn=false;
        }
        json_append(json,16384,&len,"]}");
    }
    json_append(json,16384,&len,
        "],\"notice\":\"%s\",\"ip\":\"" IPSTR "\",\"version\":\"" VERSION "\"}",
        notice,IP2STR(&ip.ip));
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
    Profiles p;size_t len=sizeof p;
    if(nvs_get_blob(store,"profiles",&p,&len)==ESP_OK&&len==sizeof p&&valid_profiles(&p))profiles=p;
    Switches sw;size_t swlen=sizeof sw;
    if(nvs_get_blob(store,"switches",&sw,&swlen)==ESP_OK&&swlen==sizeof sw&&valid_switches(&sw))switches=sw;
    IrSlots saved_ir;size_t ir_len=sizeof saved_ir;
    if(nvs_get_blob(store,"ir_meta",&saved_ir,&ir_len)==ESP_OK&&ir_len==sizeof saved_ir&&valid_ir_slots(&saved_ir))ir_slots=saved_ir;
    size_t layout_len=sizeof layout;
    if(!(nvs_get_blob(store,"layout",&layout,&layout_len)==ESP_OK&&
         layout_len==sizeof layout&&valid_layout(&layout))){
        layout=(Layout){.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1};
        migrate_layout();
    }
    bool cleared_staging=false;
    for(int i=0;i<IR_SLOTS;i++){
        char key[16];snprintf(key,sizeof key,"tir%d",i);
        if(nvs_erase_key(store,key)==ESP_OK)cleared_staging=true;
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
