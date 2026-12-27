/* SPDX-License-Identifier: GPL-3.0-or-later
 * Software ExpressLRS receiver on core 1 of an ESP32-S3, for a flight controller
 * that runs on core 0.
 *
 * It takes core 1 completely, with that core's interrupts off, the 2.4 GHz radio
 * and 128 KB of memory at 0x3fcc0000. Nothing else may use core 1 while it runs.
 * Flash writes need both cores: call elrs_air_pause first, elrs_air_resume after. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    unsigned state;                     /* 0 searching, 2 following the radio */
    bool running,live;                  /* live: stick frames are coming out */
    unsigned quality;                   /* % of recent packets received */
    uint32_t packets,frames,failsafes;
    uint32_t gaps,restarts,status;      /* lost samples; ring restarts; why it last stopped */
    uint32_t hops,hop_most_us,hop_late_us,nudges;
    unsigned busy;                      /* tenths of a percent of core 1 */
    uint32_t slice_most;                /* cycles */
} elrs_air_status_t;
/* Starts everything in the background. False if there is no memory for it. */
bool elrs_air_begin(void);
/* The newest sticks, 172..1811, AETR then switches. True once per frame. There
 * are no frames without packets, so silence means the radio is gone. */
bool elrs_air_channels(uint16_t channel[16]);
void elrs_air_pause(void);
void elrs_air_resume(void);
elrs_air_status_t elrs_air_status(void);
#ifdef __cplusplus
}
#endif
