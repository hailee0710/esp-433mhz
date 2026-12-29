#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "layout.h"

// Rolling counter RAW32 theo button id (không theo index mảng) để compact/xóa
// hoặc học lại không làm lẫn counter sang nút khác.
typedef struct {
    uint16_t id[MAX_BUTTONS];
    uint32_t value[MAX_BUTTONS];
} TxSeq;

static void tx_seq_clear(TxSeq *m){
    memset(m,0,sizeof *m);
}
static void tx_seq_prune(TxSeq *m,const Layout *l){
    for(int i=0;i<MAX_BUTTONS;i++){
        if(!m->id[i])continue;
        bool used=false;
        for(int j=0;j<MAX_BUTTONS;j++)
            if(l->buttons[j].id==m->id[i]){used=true;break;}
        if(!used){m->id[i]=0;m->value[i]=0;}
    }
}
static void tx_seq_reset(TxSeq *m,uint16_t id){
    for(int i=0;i<MAX_BUTTONS;i++)
        if(m->id[i]==id){m->value[i]=0;return;}
}
static uint32_t *tx_seq_ref(TxSeq *m,const Layout *l,uint16_t id){
    for(int i=0;i<MAX_BUTTONS;i++)
        if(m->id[i]==id)return &m->value[i];
    tx_seq_prune(m,l);
    for(int i=0;i<MAX_BUTTONS;i++){
        if(!m->id[i]){
            m->id[i]=id;
            m->value[i]=0;
            return &m->value[i];
        }
    }
    return NULL;
}
static void tx_seq_inc(TxSeq *m,const Layout *l,uint16_t id){
    uint32_t *v=tx_seq_ref(m,l,id);
    if(v)(*v)++;
}
