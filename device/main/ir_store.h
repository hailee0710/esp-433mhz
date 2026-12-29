#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "ir_state.h"
#include "layout.h"

static void ir_store_key(char *buf,size_t cap,uint16_t gen,uint16_t btn_id){
    snprintf(buf,cap,"ir%u_%u",(unsigned)gen,(unsigned)btn_id);
}
static inline uint16_t ir_store_next_gen(uint16_t gen){
    gen++;
    if(!gen)gen=1;
    return gen;
}

typedef struct {
    int (*read)(const char *key,void *buf,size_t *len);
    int (*write)(const char *key,const void *buf,size_t len);
    int (*erase)(const char *key);
    int (*commit)(void);
} IrStoreOps;

// Lưu frame IR + metadata trong cùng một lần commit; nếu một bước lỗi thì
// rollback frame cũ và layout cũ để nút đã học trước đó không bị hỏng.
static bool ir_store_save(const IrStoreOps *ops,const Layout *cur,int bi,
                          const IrFrame *frame,Layout *out){
    if(!ops || !cur || !frame || !out)return false;
    if(bi<0 || bi>=MAX_BUTTONS || !cur->buttons[bi].id)return false;
    if(!valid_ir_frame(frame))return false;
    const LayoutButton *b=&cur->buttons[bi];
    char key[16];
    ir_store_key(key,sizeof key,cur->ir_gen,b->id);
    uint32_t *old=NULL;
    size_t old_len=0;
    if(b->kind==BTN_IR){
        old_len=(size_t)b->unit*sizeof(uint32_t);
        old=malloc(old_len?old_len:1);
        if(!old)return false;
        size_t got=old_len;
        if(ops->read(key,old,&got)!=0 || got!=old_len){
            free(old);
            return false;
        }
    }
    Layout next=*cur;
    next.buttons[bi].kind=BTN_IR;
    next.buttons[bi].code=0;
    next.buttons[bi].unit=frame->n;
    bool ok=valid_layout(&next);
    if(ok && ops->write(key,frame->us,(size_t)frame->n*sizeof(uint32_t))!=0)ok=false;
    if(ok && ops->write("layout",&next,sizeof next)!=0)ok=false;
    if(ok && ops->commit()!=0)ok=false;
    if(!ok){
        if(b->kind==BTN_IR)ops->write(key,old,old_len);
        else ops->erase(key);
        ops->write("layout",cur,sizeof *cur);
        ops->commit();
        free(old);
        return false;
    }
    free(old);
    *out=next;
    return true;
}

// Kích hoạt layout mới sau khi toàn bộ frame IR thế hệ mới đã ghi xong:
// chỉ swap blob layout + commit; nếu lỗi thì giữ layout cũ và xóa key gen mới.
// Thành công thì xóa key IR thế hệ cũ.
static bool ir_store_activate(const IrStoreOps *ops,const Layout *old_layout,
                              const Layout *new_layout){
    if(!ops || !old_layout || !new_layout)return false;
    bool ok=ops->write("layout",new_layout,sizeof *new_layout)==0 &&
        ops->commit()==0;
    if(!ok){
        ops->write("layout",old_layout,sizeof *old_layout);
        for(int i=0;i<MAX_BUTTONS;i++){
            const LayoutButton *b=&new_layout->buttons[i];
            if(!b->id || b->kind!=BTN_IR)continue;
            char k[16];ir_store_key(k,sizeof k,new_layout->ir_gen,b->id);
            ops->erase(k);
        }
        ops->commit();
        return false;
    }
    for(int i=0;i<MAX_BUTTONS;i++){
        const LayoutButton *b=&old_layout->buttons[i];
        if(!b->id || b->kind!=BTN_IR)continue;
        char k[16];ir_store_key(k,sizeof k,old_layout->ir_gen,b->id);
        ops->erase(k);
    }
    ops->commit();
    return true;
}
