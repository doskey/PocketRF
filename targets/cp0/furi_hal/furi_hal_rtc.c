/* RTC for CardputerZero: backup registers are persisted to <data>/rtc.bin,
 * date/time comes from the Linux system clock (synced from the RX8130 RTC). */
#include <stdlib.h>
#include <furi_hal_rtc.h>
#include <furi_hal_debug.h>
#include <cp0_platform.h>
#include <furi.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#define TAG "FuriHalRtc"

#define FURI_HAL_RTC_HEADER_MAGIC   0x10F1
#define FURI_HAL_RTC_HEADER_VERSION 0
#define CP0_RTC_REGISTERS           32

typedef struct {
    uint16_t magic;
    uint8_t version;
    uint8_t unused;
} FuriHalRtcHeader;

typedef struct {
    uint8_t log_level    : 4;
    uint8_t log_reserved : 4;
    uint8_t flags;
    FuriHalRtcBootMode boot_mode                 : 4;
    FuriHalRtcHeapTrackMode heap_track_mode      : 2;
    FuriHalRtcLocaleUnits locale_units           : 1;
    FuriHalRtcLocaleTimeFormat locale_timeformat : 1;
    FuriHalRtcLocaleDateFormat locale_dateformat : 2;
    FuriHalRtcLogDevice log_device               : 2;
    FuriHalRtcLogBaudRate log_baud_rate          : 3;
    uint8_t reserved                             : 1;
} SystemReg;

_Static_assert(sizeof(SystemReg) == 4, "SystemReg size mismatch");

static uint32_t rtc_registers[CP0_RTC_REGISTERS];
static int64_t rtc_offset_s = 0; /* user-set time minus system time, if we can't set the clock */
static DateTime rtc_alarm;
static bool rtc_alarm_enabled = false;
static FuriHalRtcAlarmCallback rtc_alarm_callback = NULL;
static void* rtc_alarm_context = NULL;

static void rtc_persist(void) {
    char path[600];
    cp0_data_path(path, sizeof(path), "rtc.bin");
    FILE* f = fopen(path, "wb");
    if(!f) return;
    fwrite(rtc_registers, sizeof(rtc_registers), 1, f);
    fwrite(&rtc_offset_s, sizeof(rtc_offset_s), 1, f);
    fclose(f);
}

static void rtc_load(void) {
    char path[600];
    cp0_data_path(path, sizeof(path), "rtc.bin");
    FILE* f = fopen(path, "rb");
    if(!f) return;
    if(fread(rtc_registers, sizeof(rtc_registers), 1, f) != 1) {
        memset(rtc_registers, 0, sizeof(rtc_registers));
    }
    if(fread(&rtc_offset_s, sizeof(rtc_offset_s), 1, f) != 1) rtc_offset_s = 0;
    fclose(f);
}

static SystemReg rtc_system(void) {
    uint32_t value = rtc_registers[FuriHalRtcRegisterSystem];
    SystemReg reg;
    memcpy(&reg, &value, sizeof(reg));
    return reg;
}

static void rtc_system_set(SystemReg reg) {
    uint32_t value;
    memcpy(&value, &reg, sizeof(value));
    furi_hal_rtc_set_register(FuriHalRtcRegisterSystem, value);
}

void furi_hal_rtc_init_early(void) {
    rtc_load();
    FuriHalRtcHeader header;
    memcpy(&header, &rtc_registers[FuriHalRtcRegisterHeader], sizeof(header));
    if(header.magic != FURI_HAL_RTC_HEADER_MAGIC || header.version != FURI_HAL_RTC_HEADER_VERSION) {
        furi_hal_rtc_reset_registers();
    }
    if(furi_hal_rtc_is_flag_set(FuriHalRtcFlagDebug)) {
        furi_hal_debug_enable();
    }
}

void furi_hal_rtc_deinit_early(void) {
}

void furi_hal_rtc_init(void) {
    furi_log_set_level(furi_hal_rtc_get_log_level());
    /* POCKETRF_LOG_LEVEL=trace|debug|info|warn|error overrides the saved level
     * for this run only (not persisted). */
    FuriLogLevel env_level;
    const char* env = getenv("POCKETRF_LOG_LEVEL");
    if(env && furi_log_level_from_string(env, &env_level)) furi_log_set_level(env_level);
    FURI_LOG_I(TAG, "Init OK");
}

void furi_hal_rtc_prepare_for_shutdown(void) {
    rtc_persist();
}

void furi_hal_rtc_sync_shadow(void) {
}

void furi_hal_rtc_reset_registers(void) {
    memset(rtc_registers, 0, sizeof(rtc_registers));
    FuriHalRtcHeader header = {
        .magic = FURI_HAL_RTC_HEADER_MAGIC,
        .version = FURI_HAL_RTC_HEADER_VERSION,
    };
    uint32_t value;
    memcpy(&value, &header, sizeof(value));
    furi_hal_rtc_set_register(FuriHalRtcRegisterHeader, value);
}

uint32_t furi_hal_rtc_get_register(FuriHalRtcRegister reg) {
    furi_check(reg < CP0_RTC_REGISTERS);
    return rtc_registers[reg];
}

void furi_hal_rtc_set_register(FuriHalRtcRegister reg, uint32_t value) {
    furi_check(reg < CP0_RTC_REGISTERS);
    if(rtc_registers[reg] != value) {
        rtc_registers[reg] = value;
        rtc_persist();
    }
}

void furi_hal_rtc_set_log_level(uint8_t level) {
    SystemReg reg = rtc_system();
    reg.log_level = level;
    rtc_system_set(reg);
    furi_log_set_level(level);
}

uint8_t furi_hal_rtc_get_log_level(void) {
    return rtc_system().log_level;
}

void furi_hal_rtc_set_log_device(FuriHalRtcLogDevice device) {
    SystemReg reg = rtc_system();
    reg.log_device = device;
    rtc_system_set(reg);
}

FuriHalRtcLogDevice furi_hal_rtc_get_log_device(void) {
    return rtc_system().log_device;
}

void furi_hal_rtc_set_log_baud_rate(FuriHalRtcLogBaudRate baud_rate) {
    SystemReg reg = rtc_system();
    reg.log_baud_rate = baud_rate;
    rtc_system_set(reg);
}

FuriHalRtcLogBaudRate furi_hal_rtc_get_log_baud_rate(void) {
    return rtc_system().log_baud_rate;
}

void furi_hal_rtc_set_flag(FuriHalRtcFlag flag) {
    SystemReg reg = rtc_system();
    reg.flags |= flag;
    rtc_system_set(reg);
    if(flag & FuriHalRtcFlagDebug) furi_hal_debug_enable();
}

void furi_hal_rtc_reset_flag(FuriHalRtcFlag flag) {
    SystemReg reg = rtc_system();
    reg.flags &= ~flag;
    rtc_system_set(reg);
    if(flag & FuriHalRtcFlagDebug) furi_hal_debug_disable();
}

bool furi_hal_rtc_is_flag_set(FuriHalRtcFlag flag) {
    return rtc_system().flags & flag;
}

void furi_hal_rtc_set_boot_mode(FuriHalRtcBootMode mode) {
    SystemReg reg = rtc_system();
    reg.boot_mode = mode;
    rtc_system_set(reg);
}

FuriHalRtcBootMode furi_hal_rtc_get_boot_mode(void) {
    return rtc_system().boot_mode;
}

void furi_hal_rtc_set_heap_track_mode(FuriHalRtcHeapTrackMode mode) {
    SystemReg reg = rtc_system();
    reg.heap_track_mode = mode;
    rtc_system_set(reg);
}

FuriHalRtcHeapTrackMode furi_hal_rtc_get_heap_track_mode(void) {
    return rtc_system().heap_track_mode;
}

void furi_hal_rtc_set_locale_units(FuriHalRtcLocaleUnits value) {
    SystemReg reg = rtc_system();
    reg.locale_units = value;
    rtc_system_set(reg);
}

FuriHalRtcLocaleUnits furi_hal_rtc_get_locale_units(void) {
    return rtc_system().locale_units;
}

void furi_hal_rtc_set_locale_timeformat(FuriHalRtcLocaleTimeFormat value) {
    SystemReg reg = rtc_system();
    reg.locale_timeformat = value;
    rtc_system_set(reg);
}

FuriHalRtcLocaleTimeFormat furi_hal_rtc_get_locale_timeformat(void) {
    return rtc_system().locale_timeformat;
}

void furi_hal_rtc_set_locale_dateformat(FuriHalRtcLocaleDateFormat value) {
    SystemReg reg = rtc_system();
    reg.locale_dateformat = value;
    rtc_system_set(reg);
}

FuriHalRtcLocaleDateFormat furi_hal_rtc_get_locale_dateformat(void) {
    return rtc_system().locale_dateformat;
}

void furi_hal_rtc_set_datetime(DateTime* datetime) {
    furi_check(datetime);
    struct tm tm = {
        .tm_year = datetime->year - 1900,
        .tm_mon = datetime->month - 1,
        .tm_mday = datetime->day,
        .tm_hour = datetime->hour,
        .tm_min = datetime->minute,
        .tm_sec = datetime->second,
        .tm_isdst = -1,
    };
    time_t wanted = mktime(&tm);
    struct timeval tv = {.tv_sec = wanted};
    if(settimeofday(&tv, NULL) == 0) {
        rtc_offset_s = 0;
    } else {
        /* Not root: keep the requested time as an offset over the system clock. */
        rtc_offset_s = (int64_t)wanted - (int64_t)time(NULL);
    }
    rtc_persist();
}

void furi_hal_rtc_get_datetime(DateTime* datetime) {
    furi_check(datetime);
    time_t now = time(NULL) + rtc_offset_s;
    struct tm tm;
    localtime_r(&now, &tm);
    datetime->year = tm.tm_year + 1900;
    datetime->month = tm.tm_mon + 1;
    datetime->day = tm.tm_mday;
    datetime->hour = tm.tm_hour;
    datetime->minute = tm.tm_min;
    datetime->second = tm.tm_sec;
    datetime->weekday = tm.tm_wday == 0 ? 7 : tm.tm_wday;
}

void furi_hal_rtc_set_alarm(const DateTime* datetime, bool enabled) {
    if(datetime) rtc_alarm = *datetime;
    rtc_alarm_enabled = enabled;
}

bool furi_hal_rtc_get_alarm(DateTime* datetime) {
    furi_check(datetime);
    *datetime = rtc_alarm;
    return rtc_alarm_enabled;
}

void furi_hal_rtc_set_alarm_callback(FuriHalRtcAlarmCallback callback, void* context) {
    rtc_alarm_callback = callback;
    rtc_alarm_context = context;
    UNUSED(rtc_alarm_callback);
    UNUSED(rtc_alarm_context);
}

void furi_hal_rtc_set_fault_data(uint32_t value) {
    furi_hal_rtc_set_register(FuriHalRtcRegisterFaultData, value);
}

uint32_t furi_hal_rtc_get_fault_data(void) {
    return furi_hal_rtc_get_register(FuriHalRtcRegisterFaultData);
}

void furi_hal_rtc_set_pin_fails(uint32_t value) {
    furi_hal_rtc_set_register(FuriHalRtcRegisterPinFails, value);
}

uint32_t furi_hal_rtc_get_pin_fails(void) {
    return furi_hal_rtc_get_register(FuriHalRtcRegisterPinFails);
}

void furi_hal_rtc_set_pin_value(uint32_t value) {
    furi_hal_rtc_set_register(FuriHalRtcRegisterPinValue, value);
}

uint32_t furi_hal_rtc_get_pin_value(void) {
    return furi_hal_rtc_get_register(FuriHalRtcRegisterPinValue);
}

uint32_t furi_hal_rtc_get_timestamp(void) {
    DateTime datetime = {0};
    furi_hal_rtc_get_datetime(&datetime);
    return datetime_datetime_to_timestamp(&datetime);
}
