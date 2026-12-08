/* Replaces upstream lib/u8g2/u8g2_glue.c: the canvas renders into a plain
 * 128x64 u8g2 buffer and each SendBuffer hands it to the CardputerZero IO. */
#include <u8g2_glue.h>
#include "cp0_io.h"
#include "cp0_cjk.h"

static const u8x8_display_info_t cp0_display_info = {
    .chip_enable_level = 0,
    .chip_disable_level = 1,
    .tile_width = 16,
    .tile_height = 8,
    .default_x_offset = 0,
    .flipmode_x_offset = 0,
    .pixel_width = 128,
    .pixel_height = 64,
};

static uint8_t cp0_display_cb(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)arg_int;
    (void)arg_ptr;
    switch(msg) {
    case U8X8_MSG_DISPLAY_SETUP_MEMORY:
        u8x8_d_helper_display_setup_memory(u8x8, &cp0_display_info);
        return 1;
    case U8X8_MSG_DISPLAY_REFRESH:
        /* u8g2_t starts with its u8x8_t, so the full buffer is reachable here. */
        cp0_io_frame(u8g2_GetBufferPtr((u8g2_t*)u8x8));
        return 1;
    case U8X8_MSG_DISPLAY_INIT:
    case U8X8_MSG_DISPLAY_SET_POWER_SAVE:
    case U8X8_MSG_DISPLAY_SET_FLIP_MODE:
    case U8X8_MSG_DISPLAY_SET_CONTRAST:
    case U8X8_MSG_DISPLAY_DRAW_TILE:
        return 1;
    default:
        return 0;
    }
}

uint8_t u8g2_gpio_and_delay_stm32(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)u8x8;
    (void)msg;
    (void)arg_int;
    (void)arg_ptr;
    return 1;
}

uint8_t u8x8_hw_spi_stm32(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    (void)u8x8;
    (void)msg;
    (void)arg_int;
    (void)arg_ptr;
    return 1;
}

void u8g2_Setup_st756x_flipper(
    u8g2_t* u8g2,
    const u8g2_cb_t* rotation,
    u8x8_msg_cb byte_cb,
    u8x8_msg_cb gpio_and_delay_cb) {
    uint8_t tile_buf_height;
    uint8_t* buf;
    u8g2_SetupDisplay(u8g2, cp0_display_cb, u8x8_cad_001, byte_cb, gpio_and_delay_cb);
    buf = u8g2_m_16_8_f(&tile_buf_height);
    u8g2_SetupBuffer(u8g2, buf, tile_buf_height, u8g2_ll_hvline_vertical_top_lsb, rotation);
    cp0_cjk_setup(u8g2);
}

void u8x8_d_st756x_init(u8x8_t* u8x8, uint8_t contrast, uint8_t regulation_ratio, bool bias) {
    (void)u8x8;
    (void)contrast;
    (void)regulation_ratio;
    (void)bias;
}

void u8x8_d_st756x_set_contrast(u8x8_t* u8x8, int8_t contrast_offset) {
    (void)u8x8;
    (void)contrast_offset;
}

/* Unleashed's "LCD inversion" setting flips the Flipper's ST7567 panel.
 * The CardputerZero draws its own colours, so the setting has no effect. */
void u8x8_d_st756x_set_inversion(u8x8_t* u8x8, bool arg) {
    (void)u8x8;
    (void)arg;
}
