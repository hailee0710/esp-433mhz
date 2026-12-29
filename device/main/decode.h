#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>

typedef enum { UNKNOWN, RC_SWITCH, RAW32, PT2262, EV1527 } Protocol;
typedef struct { Protocol protocol; uint64_t code; unsigned bits; unsigned unit; } Decode;
static const char *const protocol_names[] = {
    "UNKNOWN_RAW", "RC_SWITCH_1", "RAW32", "PT2262_HS2260_CANDIDATE", "EV1527_CANDIDATE"
};

static bool near_pulse(int value, int target, int tolerance) {
    return abs(value-target) <= tolerance;
}

static Decode decode(const int *pulse, int n, bool truncated) {
    if (truncated) return (Decode){0};
    // A terminating sync high can be present with or without its low interval.
    int data = n;
    int sync_low = 0;
    if (data >= 2 && pulse[data-1] <= -4000 && pulse[data-2] > 0) {
        sync_low = -pulse[data-1];
        data -= 2;
    } else if (data % 2 && pulse[data-1] > 0) {
        data--;
    }
    if (data < 16 || data > 128 || data % 2) return (Decode){0};
    unsigned bits = data / 2;
    int sum = 0;
    for (int i = 0; i < data; i += 2) {
        if (pulse[i] <= 0 || pulse[i+1] >= 0) return (Decode){0};
        sum += pulse[i] - pulse[i+1];
    }
    int unit = sum / (4 * bits);
    if (unit < 125 || unit > 1000) return (Decode){0};
    uint64_t code = 0;
    bool raw_timing = bits == 32 && sync_low >= 4000 &&
        near_pulse(sync_low,8500,2500) && near_pulse(pulse[data],250,110);
    for (int i = 0; i < data; i += 2) {
        int high = pulse[i], low = -pulse[i+1];
        bool one = high > low;
        if (!near_pulse(high,one ? 3*unit : unit,one ? unit : unit/2) ||
            !near_pulse(low,one ? unit : 3*unit,one ? unit/2 : unit)) return (Decode){0};
        raw_timing = raw_timing && near_pulse(high,one ? 750 : 250,one ? 250 : 110) &&
            near_pulse(low,one ? 250 : 750,one ? 110 : 250);
        code = (code << 1) | one;
    }
    unsigned checksum_xor = (code ^ (code >> 4) ^ (code >> 8)) & 15;
    if (raw_timing && (checksum_xor == 0x5 || checksum_xor == 0x8 || checksum_xor == 0x9 ||
                       checksum_xor == 0xa))
        return (Decode){RAW32,code,bits,unit};
    // A RAW32-like frame with bad checksum remains available as unknown.
    if (raw_timing || !sync_low || !near_pulse(sync_low,31*unit,9*unit))
        return (Decode){0};
    if (bits == 24) {
        bool tri = true;
        for (int shift = 0; shift < 24; shift += 2)
            if (((code >> shift) & 3) == 2) tri = false;
        return (Decode){tri ? PT2262 : EV1527,code,bits,unit};
    }
    return (Decode){RC_SWITCH,code,bits,unit};
}
