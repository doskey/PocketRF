/* The CardputerZero has no internal flash for apps: report an empty free
 * area, so Storage > Internal info shows "0 B free". */
#include <furi_hal_flash.h>

static const unsigned char cp0_flash_free_area[1];

const void* furi_hal_flash_get_free_start_address(void) {
    return cp0_flash_free_area;
}

const void* furi_hal_flash_get_free_end_address(void) {
    return cp0_flash_free_area;
}
