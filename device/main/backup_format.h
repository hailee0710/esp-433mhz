#pragma once
#include <stdint.h>
#include <stddef.h>
#include "layout.h"
#include "ir_state.h"

#define BACKUP_MAGIC 0x53474233u  // "SGB3"
#define BACKUP_VERSION 3
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t frames;
    uint32_t total_size;
    uint32_t layout_size;
    uint32_t reserved;
} BackupHeader;
typedef struct {
    uint16_t btn_id;
    uint16_t n;
} BackupFrame;
// Kích thước tối đa của một file backup hợp lệ (64 frame IR tối đa 1024 xung).
#define BACKUP_MAX_SIZE (sizeof(BackupHeader) + sizeof(Layout) + \
    MAX_BUTTONS * (sizeof(BackupFrame) + (size_t)IR_MAX_PULSES * sizeof(uint32_t)))
