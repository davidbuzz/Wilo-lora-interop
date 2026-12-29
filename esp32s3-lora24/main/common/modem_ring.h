#pragma once
#include "modem_dsp.h"
typedef struct {
    uint32_t units,late_max,slice_max,overruns,status,detail,event_drops,bb_overruns,bb_depth_max,decode_max;
    uint32_t service_max;
    uint64_t pairs;
    uint64_t work; /* CPU cycles spent on samples, on the receiver's core */
} modem_ring_stats_t;
typedef struct {uint32_t bank,first,count,index;} modem_ring_unit_t;
bool modem_ring_init(void);
bool modem_ring_start(uint8_t node,int mix_sign,bool conjugate);
bool modem_ring_running(void);
extern volatile int64_t modem_ring_began; /* esp_timer's time of the first sample since the last start */
bool modem_ring_stop(void);
/* For a caller on the receiver's core: receives until this time of esp_timer, right here, and returns when all of it has gone to
 * the raw sink. False if samples were lost. */
bool modem_ring_listen(int64_t until);
/* Runs this once in the receiver's own task, while the receiver is stopped: there is no memory for another task of its size */
bool modem_ring_job(void (*)(void));
bool modem_ring_decoder_sink(modem_block_fn);
bool modem_ring_decoder_reset(void (*)(void));
/* Do everything on the receiver's core: this gets the ADC words themselves, in a
 * ring of 16384, and the reset function runs there too. NULL for the usual way. */
bool modem_ring_raw_sink(void (*)(const uint32_t *,unsigned first,unsigned count));
/* 3 (the default) or 2 banks of 64 KB; two leave 0x3fcb0000 to 0x3fcc0000 alone. */
bool modem_ring_banks(unsigned count);
/* Other work for the receiver's core, called between slices of samples. It does one
 * short job and returns true, or false if there is nothing to do. Set it after the sink. */
bool modem_ring_raw_service(bool (*)(void));
bool modem_ring_event(modem_message_t *);
modem_ring_stats_t modem_ring_stats(void);
bool modem_ring_capture(unsigned rate,unsigned units);
modem_ring_unit_t modem_ring_capture_unit(unsigned unit);
const uint32_t *modem_ring_bank(unsigned bank);
