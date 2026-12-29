#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define LAYOUT_MAGIC 0x4C415933u  // "LAY3": thiết bị RF/IR, nút tự do, ir_gen
#define LAYOUT_NAME_LEN 33        // 32 byte UTF-8 + NUL
#define MAX_DEVICES 48
#define MAX_BUTTONS 64
#define BUTTON_HOLD_MAX_MS 10000
enum { DEV_RF = 0, DEV_IR = 1 };
enum { BTN_EMPTY = 0, BTN_RAW32 = 1, BTN_EV1527 = 2, BTN_PT2262 = 3, BTN_IR = 4 };

static const char *notice = "Chọn nút để bắt đầu học.";

typedef struct {
    uint16_t id;
    uint8_t type;  // DEV_RF / DEV_IR
    uint8_t reserved;
    char name[LAYOUT_NAME_LEN];
} LayoutDevice;

typedef struct {
    uint32_t code;  // RAW32 hoặc mã 24-bit EV1527/PT2262
    uint16_t id;
    uint16_t unit;  // unit của EV1527/PT2262 hoặc số xung của frame IR
    uint16_t hold_ms;
    uint8_t dev;
    uint8_t kind;   // BTN_EMPTY / BTN_RAW32 / BTN_EV1527 / BTN_PT2262 / BTN_IR
    char name[LAYOUT_NAME_LEN];
} LayoutButton;

typedef struct {
    uint32_t magic;
    uint16_t next_dev;
    uint16_t next_btn;
    uint16_t ir_gen;  // thế hệ key IR hiện tại (ir<gen>_<btn_id>); đổi khi restore
    LayoutDevice devices[MAX_DEVICES];
    LayoutButton buttons[MAX_BUTTONS];
} Layout;

static Layout layout = {.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1,.ir_gen=1};

static bool valid_layout_name(const char *s){
    const char *nul=memchr(s,0,LAYOUT_NAME_LEN);
    if(!nul || nul==s)return false;
    for(const char *p=s;p<nul;p++){
        unsigned char c=(unsigned char)*p;
        if(c<32 || c==127 || c=='"' || c=='\\')return false;
    }
    return true;
}

static int layout_find_device(const Layout *l,uint16_t id){
    if(!id)return -1;
    for(int i=0;i<MAX_DEVICES;i++)if(l->devices[i].id==id)return i;
    return -1;
}

static int layout_find_button(const Layout *l,uint16_t id){
    if(!id)return -1;
    for(int i=0;i<MAX_BUTTONS;i++)if(l->buttons[i].id==id)return i;
    return -1;
}

static void layout_compact(Layout *l){
    int map[MAX_DEVICES];
    int nd=0;
    for(int i=0;i<MAX_DEVICES;i++){
        if(l->devices[i].id){
            map[i]=nd;
            if(nd!=i)l->devices[nd]=l->devices[i];
            nd++;
        }else map[i]=-1;
    }
    for(int i=nd;i<MAX_DEVICES;i++)memset(&l->devices[i],0,sizeof l->devices[i]);
    for(int i=0;i<MAX_BUTTONS;i++){
        LayoutButton *b=&l->buttons[i];
        if(!b->id)continue;
        if(b->dev>=MAX_DEVICES || map[b->dev]<0){
            b->id=0;
            continue;
        }
        b->dev=(uint8_t)map[b->dev];
    }
    int nb=0;
    for(int i=0;i<MAX_BUTTONS;i++){
        if(l->buttons[i].id){
            if(nb!=i)l->buttons[nb]=l->buttons[i];
            nb++;
        }
    }
    for(int i=nb;i<MAX_BUTTONS;i++)memset(&l->buttons[i],0,sizeof l->buttons[i]);
}

static bool valid_layout(const Layout *l){
    if(l->magic!=LAYOUT_MAGIC || !l->next_dev || !l->next_btn || !l->ir_gen)return false;
    for(int i=0;i<MAX_DEVICES;i++){
        const LayoutDevice *d=&l->devices[i];
        if(!d->id)continue;
        if(d->type>DEV_IR || !valid_layout_name(d->name))return false;
        for(int j=0;j<i;j++)
            if(l->devices[j].id==d->id)return false;
    }
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&l->buttons[i];
        if(!b->id)continue;
        if(!valid_layout_name(b->name))return false;
        if(b->dev>=MAX_DEVICES || !l->devices[b->dev].id)return false;
        if(b->hold_ms>BUTTON_HOLD_MAX_MS || b->kind>BTN_IR)return false;
        if(b->kind==BTN_EMPTY){
            if(b->code || b->unit)return false;
        }else if(b->kind==BTN_RAW32){
            if(!b->code)return false;
        }else if(b->kind==BTN_EV1527 || b->kind==BTN_PT2262){
            if(!b->code || b->code>=0x1000000u || b->unit<125 || b->unit>1000)return false;
        }else if(b->kind==BTN_IR){
            if(b->code || b->unit<6 || b->unit>1024)return false;
        }
        for(int j=0;j<i;j++){
            const LayoutButton *o=&l->buttons[j];
            if(o->id==b->id)return false;
        }
    }
    return true;
}

static uint16_t layout_alloc_id(Layout *l,bool device){
    uint16_t *counter=device?&l->next_dev:&l->next_btn;
    for(uint32_t tries=0;tries<65535;tries++){
        uint16_t id=*counter;
        if(!id)id=1;
        *counter=(uint16_t)(id+1);
        if(!*counter)*counter=1;
        bool used=false;
        if(device){
            for(int i=0;i<MAX_DEVICES;i++)if(l->devices[i].id==id){used=true;break;}
        }else{
            for(int i=0;i<MAX_BUTTONS;i++)if(l->buttons[i].id==id){used=true;break;}
        }
        if(!used)return id;
    }
    return 0;
}
