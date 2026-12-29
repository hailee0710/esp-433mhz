#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "fan_state.h"
#include "switch_state.h"
#include "ir_state.h"

#define LAYOUT_MAGIC 0x4C415931u  // "LAY1"
#define LAYOUT_NAME_LEN 33        // 32 UTF-8 bytes + NUL
#define MAX_DEVICES 48
#define MAX_BUTTONS 64
#define FAN_ROLES 9
enum { DEV_FAN = 0, DEV_SWITCH = 1, DEV_IR = 2 };

typedef struct {
    uint16_t id;
    uint8_t type;
    uint8_t fan;
    char name[LAYOUT_NAME_LEN];
} LayoutDevice;

typedef struct {
    uint16_t id;
    uint8_t dev;
    uint8_t slot;  // fan role (0..8) or switch/ir slot
    char name[LAYOUT_NAME_LEN];
} LayoutButton;

typedef struct {
    uint32_t magic;
    uint16_t next_dev;
    uint16_t next_btn;
    LayoutDevice devices[MAX_DEVICES];
    LayoutButton buttons[MAX_BUTTONS];
} Layout;

static Layout layout = {.magic=LAYOUT_MAGIC,.next_dev=1,.next_btn=1};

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

static int layout_find_button_by_slot(const Layout *l,uint8_t type,uint8_t slot){
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&l->buttons[i];
        if(!b->id || b->slot!=slot)continue;
        if(b->dev<MAX_DEVICES && l->devices[b->dev].id &&
           l->devices[b->dev].type==type)return i;
    }
    return -1;
}

static bool layout_fan_used(const Layout *l,int fan,int except_device){
    for(int i=0;i<MAX_DEVICES;i++){
        if(i==except_device)continue;
        const LayoutDevice *d=&l->devices[i];
        if(d->id && d->type==DEV_FAN && d->fan==fan)return true;
    }
    return false;
}

static bool layout_slot_used(const Layout *l,int type,int slot){
    return layout_find_button_by_slot(l,(uint8_t)type,(uint8_t)slot)>=0;
}

static void layout_compact(Layout *l){
    int map[MAX_DEVICES];
    int nd=0;
    for(int i=0;i<MAX_DEVICES;i++){
        if(l->devices[i].id){
            map[i]=nd;
            if(nd!=i)l->devices[nd]=l->devices[i];
            nd++;
        }else{
            map[i]=-1;
        }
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
    if(l->magic!=LAYOUT_MAGIC || !l->next_dev || !l->next_btn)return false;
    bool fan_used[2]={false,false};
    for(int i=0;i<MAX_DEVICES;i++){
        const LayoutDevice *d=&l->devices[i];
        if(!d->id)continue;
        if(!valid_layout_name(d->name) || d->type>DEV_IR)return false;
        if(d->type==DEV_FAN){
            if(d->fan>1 || fan_used[d->fan])return false;
            fan_used[d->fan]=true;
        }else if(d->fan!=0)return false;
        for(int j=0;j<i;j++)
            if(l->devices[j].id==d->id)return false;
    }
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&l->buttons[i];
        if(!b->id)continue;
        if(!valid_layout_name(b->name))return false;
        if(b->dev>=MAX_DEVICES || !l->devices[b->dev].id)return false;
        const LayoutDevice *d=&l->devices[b->dev];
        if(d->type==DEV_FAN){
            if(b->slot>=FAN_ROLES)return false;
        }else if(d->type==DEV_SWITCH){
            if(b->slot>=MAX_SWITCHES)return false;
        }else if(d->type==DEV_IR){
            if(b->slot>=IR_SLOTS)return false;
        }else return false;
        for(int j=0;j<i;j++){
            const LayoutButton *o=&l->buttons[j];
            if(o->id==b->id)return false;
            if(!o->id)continue;
            if(d->type==DEV_FAN){
                if(o->dev==b->dev && o->slot==b->slot)return false;
            }else if(l->devices[o->dev].type==d->type && o->slot==b->slot){
                return false;
            }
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
