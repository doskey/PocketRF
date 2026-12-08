/* Power HAL on Linux: battery data from /sys/class/power_supply when the board
 * exposes a battery, "reset" re-executes PocketRF and "off" returns to the
 * launcher. Charger control is owned by the OS and is not exposed. */
#include <furi_hal_power.h>
#include <cp0_platform.h>
#include <furi.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#define TAG "FuriHalPower"

static struct {
    char battery[160]; /* sysfs dir of the battery, empty when none */
    char usb[160];
    volatile uint16_t insomnia;
    bool otg;
} power;

static bool sysfs_read_str(const char* dir, const char* name, char* out, size_t size) {
    if(!dir[0]) return false;
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE* f = fopen(path, "r");
    if(!f) return false;
    bool ok = fgets(out, (int)size, f) != NULL;
    fclose(f);
    if(ok) out[strcspn(out, "\n")] = '\0';
    return ok;
}

static bool sysfs_read_long(const char* dir, const char* name, long* out) {
    char buf[64];
    if(!sysfs_read_str(dir, name, buf, sizeof(buf))) return false;
    return sscanf(buf, "%ld", out) == 1;
}

void furi_hal_power_init(void) {
    const char* base = "/sys/class/power_supply";
    DIR* dir = opendir(base);
    if(!dir) return;
    struct dirent* e;
    while((e = readdir(dir))) {
        if(e->d_name[0] == '.') continue;
        char path[160], type[32];
        snprintf(path, sizeof(path), "%s/%s", base, e->d_name);
        if(!sysfs_read_str(path, "type", type, sizeof(type))) continue;
        if(!strcmp(type, "Battery") && !power.battery[0]) {
            snprintf(power.battery, sizeof(power.battery), "%s", path);
        } else if((!strcmp(type, "USB") || !strcmp(type, "Mains")) && !power.usb[0]) {
            snprintf(power.usb, sizeof(power.usb), "%s", path);
        }
    }
    closedir(dir);
    FURI_LOG_I(TAG, "battery: %s", power.battery[0] ? power.battery : "none");
}

bool furi_hal_power_gauge_is_ok(void) {
    return true;
}

bool furi_hal_power_is_shutdown_requested(void) {
    return false;
}

uint16_t furi_hal_power_insomnia_level(void) {
    return power.insomnia;
}

void furi_hal_power_insomnia_enter(void) {
    FURI_CRITICAL_ENTER();
    furi_check(power.insomnia < UINT8_MAX);
    power.insomnia++;
    FURI_CRITICAL_EXIT();
}

void furi_hal_power_insomnia_exit(void) {
    FURI_CRITICAL_ENTER();
    furi_check(power.insomnia > 0);
    power.insomnia--;
    FURI_CRITICAL_EXIT();
}

bool furi_hal_power_sleep_available(void) {
    return false;
}

void furi_hal_power_sleep(void) {
}

uint8_t furi_hal_power_get_pct(void) {
    long v;
    if(sysfs_read_long(power.battery, "capacity", &v)) return v < 0 ? 0 : (v > 100 ? 100 : v);
    return 100;
}

uint8_t furi_hal_power_get_bat_health_pct(void) {
    long full, design;
    if(sysfs_read_long(power.battery, "charge_full", &full) &&
       sysfs_read_long(power.battery, "charge_full_design", &design) && design > 0) {
        long pct = full * 100 / design;
        return pct > 100 ? 100 : (uint8_t)pct;
    }
    return 100;
}

bool furi_hal_power_is_charging(void) {
    char status[32];
    if(sysfs_read_str(power.battery, "status", status, sizeof(status)))
        return !strcmp(status, "Charging") || !strcmp(status, "Full");
    long online;
    if(sysfs_read_long(power.usb, "online", &online)) return online != 0;
    return !power.battery[0]; /* no battery: running from USB */
}

bool furi_hal_power_is_charging_done(void) {
    char status[32];
    if(sysfs_read_str(power.battery, "status", status, sizeof(status)))
        return !strcmp(status, "Full");
    return !power.battery[0];
}

void furi_hal_power_shutdown(void) {
    cp0_platform_exit(0);
}

void furi_hal_power_off(void) {
    cp0_platform_exit(0);
}

void furi_hal_power_reset(void) {
    cp0_platform_restart();
}

bool furi_hal_power_enable_otg(void) {
    power.otg = true;
    return true;
}

void furi_hal_power_disable_otg(void) {
    power.otg = false;
}

bool furi_hal_power_check_otg_fault(void) {
    return false;
}

void furi_hal_power_check_otg_status(void) {
}

bool furi_hal_power_is_otg_enabled(void) {
    return power.otg;
}

float furi_hal_power_get_battery_charge_voltage_limit(void) {
    long v;
    if(sysfs_read_long(power.battery, "voltage_max", &v)) return v / 1e6f;
    return 4.2f;
}

void furi_hal_power_set_battery_charge_voltage_limit(float voltage) {
    UNUSED(voltage);
}

static uint32_t battery_mah(const char* name) {
    long v;
    if(sysfs_read_long(power.battery, name, &v) && v > 0) return (uint32_t)(v / 1000);
    return 0;
}

/* Without a fuel gauge that reports charge (no charge_full in sysfs), use a
 * nominal capacity and the percentage, so apps that divide remaining by full
 * (FindMy's battery level) never divide by zero. */
#define CP0_NOMINAL_CAPACITY_MAH 1000

uint32_t furi_hal_power_get_battery_full_capacity(void) {
    uint32_t full = battery_mah("charge_full");
    return full ? full : CP0_NOMINAL_CAPACITY_MAH;
}

uint32_t furi_hal_power_get_battery_remaining_capacity(void) {
    if(battery_mah("charge_full")) return battery_mah("charge_now");
    return CP0_NOMINAL_CAPACITY_MAH * furi_hal_power_get_pct() / 100;
}

uint32_t furi_hal_power_get_battery_design_capacity(void) {
    return battery_mah("charge_full_design");
}

float furi_hal_power_get_battery_voltage(FuriHalPowerIC ic) {
    UNUSED(ic);
    long v;
    if(sysfs_read_long(power.battery, "voltage_now", &v)) return v / 1e6f;
    return 0.f;
}

float furi_hal_power_get_battery_current(FuriHalPowerIC ic) {
    UNUSED(ic);
    long v;
    if(sysfs_read_long(power.battery, "current_now", &v)) return v / 1e6f;
    return 0.f;
}

float furi_hal_power_get_battery_temperature(FuriHalPowerIC ic) {
    UNUSED(ic);
    long v;
    if(sysfs_read_long(power.battery, "temp", &v)) return v / 10.f;
    return 25.f;
}

float furi_hal_power_get_usb_voltage(void) {
    long v;
    if(sysfs_read_long(power.usb, "voltage_now", &v)) return v / 1e6f;
    return 5.f;
}

void furi_hal_power_enable_external_3_3v(void) {
}

void furi_hal_power_disable_external_3_3v(void) {
}

void furi_hal_power_suppress_charge_enter(void) {
}

void furi_hal_power_suppress_charge_exit(void) {
}

void furi_hal_power_info_get(PropertyValueCallback out, char sep, void* context) {
    furi_check(out);
    FuriString* value = furi_string_alloc();
    FuriString* key = furi_string_alloc();
    PropertyValueContext ctx = {
        .key = key, .value = value, .out = out, .sep = sep, .last = false, .context = context};
    if(sep == '.') {
        property_value_out(&ctx, NULL, 2, "format", "major", "2");
        property_value_out(&ctx, NULL, 2, "format", "minor", "1");
    } else {
        property_value_out(&ctx, NULL, 3, "power", "info", "major", "2");
        property_value_out(&ctx, NULL, 3, "power", "info", "minor", "1");
    }
    uint8_t charge = furi_hal_power_get_pct();
    property_value_out(&ctx, "%u", 2, "charge", "level", charge);
    const char* state = furi_hal_power_is_charging() ?
                            (charge < 100 && !furi_hal_power_is_charging_done() ? "charging" :
                                                                                   "charged") :
                            "discharging";
    property_value_out(&ctx, NULL, 2, "charge", "state", state);
    property_value_out(
        &ctx,
        "%u",
        3,
        "charge",
        "voltage",
        "limit",
        (unsigned)(furi_hal_power_get_battery_charge_voltage_limit() * 1000.f));
    property_value_out(
        &ctx,
        "%u",
        2,
        "battery",
        "voltage",
        (unsigned)(furi_hal_power_get_battery_voltage(FuriHalPowerICFuelGauge) * 1000.f));
    property_value_out(
        &ctx,
        "%d",
        2,
        "battery",
        "current",
        (int)(furi_hal_power_get_battery_current(FuriHalPowerICFuelGauge) * 1000.f));
    property_value_out(
        &ctx,
        "%d",
        2,
        "battery",
        "temp",
        (int)furi_hal_power_get_battery_temperature(FuriHalPowerICFuelGauge));
    property_value_out(&ctx, "%u", 2, "battery", "health", furi_hal_power_get_bat_health_pct());
    property_value_out(
        &ctx, "%lu", 2, "capacity", "remain", furi_hal_power_get_battery_remaining_capacity());
    property_value_out(
        &ctx, "%lu", 2, "capacity", "full", furi_hal_power_get_battery_full_capacity());
    ctx.last = true;
    property_value_out(
        &ctx, "%lu", 2, "capacity", "design", furi_hal_power_get_battery_design_capacity());
    furi_string_free(key);
    furi_string_free(value);
}

void furi_hal_power_debug_get(PropertyValueCallback out, void* context) {
    furi_check(out);
    FuriString* value = furi_string_alloc();
    FuriString* key = furi_string_alloc();
    PropertyValueContext ctx = {
        .key = key, .value = value, .out = out, .sep = '.', .last = false, .context = context};
    property_value_out(&ctx, NULL, 2, "format", "major", "1");
    ctx.last = true;
    property_value_out(&ctx, NULL, 2, "format", "minor", "0");
    furi_string_free(key);
    furi_string_free(value);
}
