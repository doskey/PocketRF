/* "cc1101_ext" radio device that is never connected (see application.fam). */
#include <lib/subghz/devices/types.h>

static bool stub_false(void) {
    return false;
}
static bool stub_begin(SubGhzDeviceConf* conf) {
    UNUSED(conf);
    return false;
}
static void stub_void(void) {
}
static void stub_load_preset(FuriHalSubGhzPreset preset, uint8_t* preset_data) {
    UNUSED(preset);
    UNUSED(preset_data);
}
static uint32_t stub_set_frequency(uint32_t frequency) {
    return frequency;
}
static bool stub_is_frequency_valid(uint32_t frequency) {
    UNUSED(frequency);
    return false;
}
static void stub_mirror_pin(const GpioPin* gpio) {
    UNUSED(gpio);
}
static const GpioPin* stub_data_gpio(void) {
    return NULL;
}
static bool stub_start_async_tx(void* callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
    return false;
}
static void stub_start_async_rx(void* callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}
static float stub_rssi(void) {
    return -100.0f;
}
static uint8_t stub_lqi(void) {
    return 0;
}
static void stub_read_packet(uint8_t* data, uint8_t* size) {
    UNUSED(data);
    if(size) *size = 0;
}
static void stub_write_packet(const uint8_t* data, uint8_t size) {
    UNUSED(data);
    UNUSED(size);
}

static const SubGhzDeviceInterconnect stub_interconnect = {
    .begin = stub_begin,
    .end = stub_void,
    .is_connect = stub_false,
    .reset = stub_void,
    .sleep = stub_void,
    .idle = stub_void,
    .load_preset = stub_load_preset,
    .set_frequency = stub_set_frequency,
    .is_frequency_valid = stub_is_frequency_valid,
    .set_async_mirror_pin = stub_mirror_pin,
    .get_data_gpio = stub_data_gpio,
    .set_tx = stub_false,
    .flush_tx = stub_void,
    .start_async_tx = stub_start_async_tx,
    .is_async_complete_tx = stub_false,
    .stop_async_tx = stub_void,
    .set_rx = stub_void,
    .flush_rx = stub_void,
    .start_async_rx = stub_start_async_rx,
    .stop_async_rx = stub_void,
    .get_rssi = stub_rssi,
    .get_lqi = stub_lqi,
    .rx_pipe_not_empty = stub_false,
    .is_rx_data_crc_valid = stub_false,
    .read_packet = stub_read_packet,
    .write_packet = stub_write_packet,
};

static const SubGhzDevice stub_device = {
    .name = "cc1101_ext",
    .interconnect = &stub_interconnect,
};

static const FlipperAppPluginDescriptor stub_descriptor = {
    .appid = SUBGHZ_RADIO_DEVICE_PLUGIN_APP_ID,
    .ep_api_version = SUBGHZ_RADIO_DEVICE_PLUGIN_API_VERSION,
    .entry_point = &stub_device,
};

const FlipperAppPluginDescriptor* subghz_device_cc1101_ext_ep(void) {
    return &stub_descriptor;
}
