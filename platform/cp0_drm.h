#pragma once
/* Optional DRM output for the fbdev backend (see cp0_drm.c). */
#include <stdbool.h>
#include <stdint.h>

/** Take over the panel behind `fb_path` through DRM (POCKETRF_DRM=0 disables,
 *  POCKETRF_DRM=/dev/dri/cardN picks the card). False: keep using fbdev. */
bool cp0_drm_open(const char* fb_path);
/** Queue a 320x170 RGB565 frame; a helper thread sends the changed rows. */
void cp0_drm_present(const uint16_t* rgb565);
/** Stop and give the panel back to the fbdev console. Safe on exit paths. */
void cp0_drm_close(void);
bool cp0_drm_active(void);
