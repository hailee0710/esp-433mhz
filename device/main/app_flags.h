#pragma once
#include <stdbool.h>

static volatile bool restoring=false;
static volatile bool backing_up=false;
static volatile bool ota_busy=false;
