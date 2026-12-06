/* Bluetooth LE for CardputerZero on BlueZ (D-Bus).
 *
 * The Flipper BLE stack runs on the STM32WB radio core and is driven through
 * ACI commands and events. Here the same upper layers run unchanged (GATT
 * services, serial and HID profiles, the bt service) on top of:
 *
 *  - the ACI GATT commands they use (aci_gatt_add_service/char/desc,
 *    aci_gatt_update_char_value[_ext], del), which build a local attribute
 *    table exported to BlueZ as a GATT application (GattManager1);
 *  - ACI events synthesized from BlueZ calls: WriteValue becomes
 *    ACI_GATT_ATTRIBUTE_MODIFIED, StartNotify/StopNotify write the CCCD,
 *    Confirm (or a short timeout) becomes ACI_GATT_SERVER_CONFIRMATION;
 *  - the GAP API (gap.h) on LEAdvertisingManager1, Agent1 and Device1.
 *
 * libdbus runs in a plain pthread ("bluez thread"). It never calls furi; it
 * exchanges events and commands with the furi side through mutex-protected
 * queues. A furi thread ("BleGap") delivers events to services and to the
 * GAP callback, which may block (pairing dialogs), like the STM32 BLE thread.
 *
 * Environment: POCKETRF_BT_ADAPTER (default /org/bluez/hci0), POCKETRF_BT=0 to
 * disable Bluetooth. */
#include <dbus/dbus.h>

#include <furi.h>
#include <furi_hal_bt.h>
#include <gap.h>
#include <extra_beacon.h>
#include <ble/ble.h>
#include <tl/tl.h>
#include <furi_ble/event_dispatcher.h>
#include <cp0_platform.h>
#include <cp0_bluez.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define TAG "Cp0BlueZ"

/* The bluez thread is a plain pthread and must not call furi (logging
 * included), so it writes to stderr directly. */
#define BZ_LOG(fmt, ...) fprintf(stderr, "[BlueZ] " fmt "\n", ##__VA_ARGS__)

#define BZ_ROOT        "/org/pocketrf"
#define BZ_APP_PATH    BZ_ROOT "/gatt"
#define BZ_ADV_PATH    BZ_ROOT "/adv0"
#define BZ_BEACON_PATH BZ_ROOT "/adv1"
#define BZ_AGENT_PATH  BZ_ROOT "/agent"

#define BZ_MAX_SERVICES 8
#define BZ_MAX_CHARS    32
#define BZ_VALUE_MAX    512
#define BZ_EVENT_QUEUE  64
#define BZ_OUT_QUEUE    128

typedef enum {
    BzOutValue, /* PropertiesChanged(Value) on a characteristic */
    BzOutDisconnect, /* Device1.Disconnect on the peer */
    BzOutReply, /* answer a deferred Agent1 call */
} BzOutType;

typedef struct BzOut {
    BzOutType type;
    uint8_t chr;
    bool accept;
    DBusMessage* pending;
    uint16_t len;
    uint8_t data[];
} BzOut;

/* ------------------------------------------------------------------ */
/* Attribute table                                                     */
/* ------------------------------------------------------------------ */

typedef struct {
    bool used;
    uint16_t handle;
    char uuid[40];
    bool primary;
    uint8_t index;
} BzService;

typedef struct {
    bool used;
    uint16_t svc_handle;
    uint16_t handle; /* declaration; value = +1, CCCD = +2 */
    char uuid[40];
    uint8_t properties;
    uint8_t security;
    bool is_variable;
    uint8_t value[BZ_VALUE_MAX];
    uint16_t value_len;
    uint16_t value_max;
    bool notifying;
    bool indicate_pending; /* waiting for Confirm */
    uint64_t indicate_sent_us;
    uint8_t index;
    /* one descriptor at most (that is all Flipper services use) */
    bool has_desc;
    uint16_t desc_handle;
    char desc_uuid[40];
    uint8_t desc_value[64];
    uint8_t desc_len;
    uint8_t desc_security;
    uint8_t desc_access;
    /* ext update reassembly */
    uint8_t pending[BZ_VALUE_MAX];
    uint16_t pending_len;
} BzChar;

typedef enum {
    BzEventAttributeModified,
    BzEventServerConfirmation,
    BzEventGap,
    BzEventPairingConfirm, /* needs an answer */
} BzEventType;

typedef struct {
    BzEventType type;
    uint16_t attr_handle;
    uint16_t len;
    uint8_t data[BZ_VALUE_MAX];
    GapEvent gap;
    DBusMessage* pending; /* for BzEventPairingConfirm */
} BzEvent;

static struct {
    pthread_mutex_t lock;
    bool lock_ready;
    BzService services[BZ_MAX_SERVICES];
    BzChar chars[BZ_MAX_CHARS];
    uint16_t next_handle;
    bool app_dirty;
    bool app_registered;

    /* connection state */
    DBusConnection* conn;
    char adapter[128];
    atomic_bool thread_running;
    atomic_bool adapter_ok;
    atomic_bool connected;
    char device[160];
    uint16_t mtu;

    /* GAP */
    GapConfig config;
    bool config_set;
    GapEventCallback callback;
    void* callback_context;
    atomic_int state; /* GapState */
    bool want_adv; /* furi side asks for advertising */
    bool adv_registered;
    bool agent_registered;

    /* extra beacon */
    GapExtraBeaconConfig beacon_config;
    bool beacon_config_set;
    uint8_t beacon_data[EXTRA_BEACON_MAX_DATA_SIZE];
    uint8_t beacon_len;
    bool want_beacon;
    bool beacon_registered;
    atomic_int beacon_state;

    /* queues */
    BzEvent* events[BZ_EVENT_QUEUE];
    size_t ev_head, ev_tail;
    bool commands_pending; /* furi -> bluez thread: re-evaluate desired state */

    FuriThread* gap_thread;
    atomic_bool gap_thread_stop;

    /* furi -> bluez thread D-Bus work, under lock */
    struct BzOut* out[BZ_OUT_QUEUE];
    size_t out_head, out_tail;
    unsigned out_dropped;
    unsigned leaked_replies;
} bz = {.next_handle = 1, .state = GapStateUninitialized, .mtu = 23};

/* furi threads are FreeRTOS tasks: one runs at a time and the scheduler does
 * not know about pthread locks. A task blocking in pthread_mutex_lock while
 * a lower-priority task holds the lock would stall everything, so tasks spin
 * on trylock and yield a tick; only the bluez thread (a real pthread)
 * blocks. For the same reason tasks never call libdbus: outgoing D-Bus
 * traffic goes through the out queue below. */
static __thread bool bz_on_bluez_thread;

static void bz_lock(void) {
    if(bz_on_bluez_thread) {
        pthread_mutex_lock(&bz.lock);
        return;
    }
    while(pthread_mutex_trylock(&bz.lock) != 0) {
        furi_delay_tick(1);
    }
}

static void bz_unlock(void) {
    pthread_mutex_unlock(&bz.lock);
}

/* Called with bz.lock held. */
static void bz_push_out_locked(BzOutType type, uint8_t chr, const uint8_t* data, uint16_t len) {
    size_t next = (bz.out_head + 1) % BZ_OUT_QUEUE;
    if(next == bz.out_tail) {
        bz.out_dropped++;
        return;
    }
    BzOut* out = malloc(sizeof(BzOut) + len);
    if(!out) return;
    memset(out, 0, sizeof(BzOut));
    out->type = type;
    out->chr = chr;
    out->len = len;
    if(len) memcpy(out->data, data, len);
    bz.out[bz.out_head] = out;
    bz.out_head = next;
}

static BzOut* bz_pop_out(void) {
    BzOut* out = NULL;
    bz_lock();
    if(bz.out_tail != bz.out_head) {
        out = bz.out[bz.out_tail];
        bz.out_tail = (bz.out_tail + 1) % BZ_OUT_QUEUE;
    }
    bz_unlock();
    return out;
}

static void bz_uuid16_to_str(uint16_t uuid, char* out) {
    sprintf(out, "0000%04x-0000-1000-8000-00805f9b34fb", uuid);
}

static void bz_uuid128_to_str(const uint8_t* le, char* out) {
    /* ST stores 128-bit UUIDs little-endian */
    uint8_t b[16];
    for(int i = 0; i < 16; i++) b[i] = le[15 - i];
    sprintf(
        out,
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
        b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

static void bz_uuid_to_str(uint8_t type, const uint8_t* uuid, char* out) {
    if(type == UUID_TYPE_16) {
        uint16_t u16 = uuid[0] | (uuid[1] << 8);
        bz_uuid16_to_str(u16, out);
    } else {
        bz_uuid128_to_str(uuid, out);
    }
}

static BzChar* bz_char_by_handle(uint16_t svc_handle, uint16_t char_handle) {
    for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
        if(bz.chars[i].used && bz.chars[i].handle == char_handle &&
           (svc_handle == 0 || bz.chars[i].svc_handle == svc_handle))
            return &bz.chars[i];
    }
    return NULL;
}

static BzService* bz_service_by_handle(uint16_t handle) {
    for(size_t i = 0; i < BZ_MAX_SERVICES; i++) {
        if(bz.services[i].used && bz.services[i].handle == handle) return &bz.services[i];
    }
    return NULL;
}

/* Event queue (bluez thread -> furi). Called with bz.lock held. */
static void bz_push_event_locked(BzEvent* event) {
    size_t next = (bz.ev_head + 1) % BZ_EVENT_QUEUE;
    if(next == bz.ev_tail) {
        if(event->pending) {
            DBusMessage* err = dbus_message_new_error(event->pending, "org.bluez.Error.Rejected", "busy");
            dbus_connection_send(bz.conn, err, NULL);
            dbus_message_unref(err);
            dbus_message_unref(event->pending);
        }
        free(event);
        return;
    }
    bz.events[bz.ev_head] = event;
    bz.ev_head = next;
}

static void bz_push_gap_event_locked(GapEventType type, uint32_t data) {
    BzEvent* event = calloc(1, sizeof(BzEvent));
    event->type = BzEventGap;
    event->gap.type = type;
    if(type == GapEventTypeUpdateMTU) {
        event->gap.data.max_packet_size = (uint16_t)data;
    } else {
        event->gap.data.pin_code = data;
    }
    bz_push_event_locked(event);
}

static void bz_push_attr_modified_locked(uint16_t attr_handle, const uint8_t* data, uint16_t len) {
    BzEvent* event = calloc(1, sizeof(BzEvent));
    event->type = BzEventAttributeModified;
    event->attr_handle = attr_handle;
    event->len = len > BZ_VALUE_MAX ? BZ_VALUE_MAX : len;
    memcpy(event->data, data, event->len);
    bz_push_event_locked(event);
}

static void bz_push_confirmation_locked(void) {
    BzEvent* event = calloc(1, sizeof(BzEvent));
    event->type = BzEventServerConfirmation;
    bz_push_event_locked(event);
}

/* ------------------------------------------------------------------ */
/* ACI GATT commands (furi side)                                       */
/* ------------------------------------------------------------------ */

tBleStatus aci_gatt_add_service(
    uint8_t Service_UUID_Type,
    const Service_UUID_t* Service_UUID,
    uint8_t Service_Type,
    uint8_t Max_Attribute_Records,
    uint16_t* Service_Handle) {
    UNUSED(Max_Attribute_Records);
    bz_lock();
    tBleStatus status = BLE_STATUS_INSUFFICIENT_RESOURCES;
    for(size_t i = 0; i < BZ_MAX_SERVICES; i++) {
        BzService* svc = &bz.services[i];
        if(svc->used) continue;
        memset(svc, 0, sizeof(*svc));
        svc->used = true;
        svc->index = i;
        svc->handle = bz.next_handle++;
        svc->primary = Service_Type == PRIMARY_SERVICE;
        bz_uuid_to_str(Service_UUID_Type, (const uint8_t*)Service_UUID, svc->uuid);
        *Service_Handle = svc->handle;
        bz.app_dirty = true;
        bz.commands_pending = true;
        status = BLE_STATUS_SUCCESS;
        break;
    }
    bz_unlock();
    return status;
}

tBleStatus aci_gatt_add_char(
    uint16_t Service_Handle,
    uint8_t Char_UUID_Type,
    const Char_UUID_t* Char_UUID,
    uint16_t Char_Value_Length,
    uint8_t Char_Properties,
    uint8_t Security_Permissions,
    uint8_t GATT_Evt_Mask,
    uint8_t Enc_Key_Size,
    uint8_t Is_Variable,
    uint16_t* Char_Handle) {
    UNUSED(GATT_Evt_Mask);
    UNUSED(Enc_Key_Size);
    bz_lock();
    tBleStatus status = BLE_STATUS_INSUFFICIENT_RESOURCES;
    if(!bz_service_by_handle(Service_Handle)) {
        bz_unlock();
        return BLE_STATUS_INVALID_PARAMS;
    }
    for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
        BzChar* chr = &bz.chars[i];
        if(chr->used) continue;
        memset(chr, 0, sizeof(*chr));
        chr->used = true;
        chr->index = i;
        chr->svc_handle = Service_Handle;
        chr->handle = bz.next_handle;
        bz.next_handle += 4; /* declaration, value, CCCD, descriptor */
        bz_uuid_to_str(Char_UUID_Type, (const uint8_t*)Char_UUID, chr->uuid);
        chr->properties = Char_Properties;
        chr->security = Security_Permissions;
        chr->is_variable = Is_Variable;
        chr->value_max = Char_Value_Length > BZ_VALUE_MAX ? BZ_VALUE_MAX : Char_Value_Length;
        chr->value_len = Is_Variable ? 0 : chr->value_max;
        *Char_Handle = chr->handle;
        bz.app_dirty = true;
        bz.commands_pending = true;
        status = BLE_STATUS_SUCCESS;
        break;
    }
    bz_unlock();
    return status;
}

tBleStatus aci_gatt_add_char_desc(
    uint16_t Service_Handle,
    uint16_t Char_Handle,
    uint8_t Char_Desc_Uuid_Type,
    const Char_Desc_Uuid_t* Char_Desc_Uuid,
    uint8_t Char_Desc_Value_Max_Len,
    uint8_t Char_Desc_Value_Length,
    const uint8_t* Char_Desc_Value,
    uint8_t Security_Permissions,
    uint8_t Access_Permissions,
    uint8_t GATT_Evt_Mask,
    uint8_t Enc_Key_Size,
    uint8_t Is_Variable,
    uint16_t* Char_Desc_Handle) {
    UNUSED(Char_Desc_Value_Max_Len);
    UNUSED(GATT_Evt_Mask);
    UNUSED(Enc_Key_Size);
    UNUSED(Is_Variable);
    bz_lock();
    BzChar* chr = bz_char_by_handle(Service_Handle, Char_Handle);
    if(!chr || chr->has_desc) {
        bz_unlock();
        return BLE_STATUS_INVALID_PARAMS;
    }
    chr->has_desc = true;
    chr->desc_handle = chr->handle + 3;
    bz_uuid_to_str(Char_Desc_Uuid_Type, (const uint8_t*)Char_Desc_Uuid, chr->desc_uuid);
    chr->desc_len = Char_Desc_Value_Length > sizeof(chr->desc_value) ? sizeof(chr->desc_value) :
                                                                       Char_Desc_Value_Length;
    if(Char_Desc_Value) memcpy(chr->desc_value, Char_Desc_Value, chr->desc_len);
    chr->desc_security = Security_Permissions;
    chr->desc_access = Access_Permissions;
    *Char_Desc_Handle = chr->desc_handle;
    bz.app_dirty = true;
    bz.commands_pending = true;
    bz_unlock();
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gatt_del_char(uint16_t Serv_Handle, uint16_t Char_Handle) {
    bz_lock();
    BzChar* chr = bz_char_by_handle(Serv_Handle, Char_Handle);
    if(chr) {
        chr->used = false;
        bz.app_dirty = true;
        bz.commands_pending = true;
    }
    bz_unlock();
    return chr ? BLE_STATUS_SUCCESS : BLE_STATUS_INVALID_PARAMS;
}

tBleStatus aci_gatt_del_service(uint16_t Serv_Handle) {
    bz_lock();
    BzService* svc = bz_service_by_handle(Serv_Handle);
    if(svc) {
        svc->used = false;
        for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
            if(bz.chars[i].used && bz.chars[i].svc_handle == Serv_Handle) bz.chars[i].used = false;
        }
        bz.app_dirty = true;
        bz.commands_pending = true;
    }
    bz_unlock();
    return svc ? BLE_STATUS_SUCCESS : BLE_STATUS_INVALID_PARAMS;
}

static char* bz_char_path(const BzChar* chr, char* out, size_t size);
static void bz_emit_value_changed(BzChar* chr, const uint8_t* data, uint16_t len);

/* Store the value; with notify/indicate enabled also send it (in MTU-sized
 * pieces: the serial profile streams, so splitting is safe). Lock held. */
static void bz_set_value_locked(BzChar* chr, const uint8_t* data, uint16_t len) {
    if(len > BZ_VALUE_MAX) len = BZ_VALUE_MAX;
    memcpy(chr->value, data, len);
    chr->value_len = len;
    if(!chr->notifying || !atomic_load(&bz.connected) || !bz.conn) return;
    uint16_t chunk = bz.mtu > 3 ? bz.mtu - 3 : 20;
    for(uint16_t offset = 0; offset < len; offset += chunk) {
        uint16_t n = (len - offset) < chunk ? (len - offset) : chunk;
        bz_push_out_locked(BzOutValue, (uint8_t)(chr - bz.chars), data + offset, n);
    }
    if(chr->properties & CHAR_PROP_INDICATE) {
        chr->indicate_pending = true;
        chr->indicate_sent_us = cp0_time_us();
    } else {
        bz_push_confirmation_locked();
    }
}

tBleStatus aci_gatt_update_char_value(
    uint16_t Service_Handle,
    uint16_t Char_Handle,
    uint8_t Val_Offset,
    uint8_t Char_Value_Length,
    const uint8_t* Char_Value) {
    bz_lock();
    BzChar* chr = bz_char_by_handle(Service_Handle, Char_Handle);
    if(!chr) {
        bz_unlock();
        return BLE_STATUS_INVALID_PARAMS;
    }
    uint8_t buffer[BZ_VALUE_MAX];
    memcpy(buffer, chr->value, chr->value_len);
    uint16_t len = Val_Offset + Char_Value_Length;
    if(len > BZ_VALUE_MAX) len = BZ_VALUE_MAX;
    if(Char_Value && Char_Value_Length) memcpy(buffer + Val_Offset, Char_Value, len - Val_Offset);
    if(!chr->is_variable && chr->value_len > len) len = chr->value_len;
    bz_set_value_locked(chr, buffer, len);
    bz_unlock();
    return BLE_STATUS_SUCCESS;
}

tBleStatus aci_gatt_update_char_value_ext(
    uint16_t Conn_Handle_To_Notify,
    uint16_t Service_Handle,
    uint16_t Char_Handle,
    uint8_t Update_Type,
    uint16_t Char_Length,
    uint16_t Value_Offset,
    uint8_t Value_Length,
    const uint8_t* Value) {
    UNUSED(Conn_Handle_To_Notify);
    bz_lock();
    BzChar* chr = bz_char_by_handle(Service_Handle, Char_Handle);
    if(!chr || Value_Offset + Value_Length > BZ_VALUE_MAX) {
        bz_unlock();
        return BLE_STATUS_INVALID_PARAMS;
    }
    memcpy(chr->pending + Value_Offset, Value, Value_Length);
    chr->pending_len = Char_Length > BZ_VALUE_MAX ? BZ_VALUE_MAX : Char_Length;
    if(Update_Type != 0x00) { /* last piece: notify/indicate the whole value */
        bz_set_value_locked(chr, chr->pending, chr->pending_len);
    }
    bz_unlock();
    return BLE_STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* D-Bus helpers (bluez thread)                                        */
/* ------------------------------------------------------------------ */

static char* bz_service_path(const BzService* svc, char* out, size_t size) {
    snprintf(out, size, BZ_APP_PATH "/service%u", svc->index);
    return out;
}

static char* bz_char_path(const BzChar* chr, char* out, size_t size) {
    BzService* svc = bz_service_by_handle(chr->svc_handle);
    snprintf(out, size, BZ_APP_PATH "/service%u/char%u", svc ? svc->index : 0, chr->index);
    return out;
}

static char* bz_desc_path(const BzChar* chr, char* out, size_t size) {
    char base[96];
    snprintf(out, size, "%s/desc0", bz_char_path(chr, base, sizeof(base)));
    return out;
}

static void bz_append_bytes(DBusMessageIter* iter, const uint8_t* data, int len) {
    DBusMessageIter array;
    dbus_message_iter_open_container(iter, DBUS_TYPE_ARRAY, DBUS_TYPE_BYTE_AS_STRING, &array);
    dbus_message_iter_append_fixed_array(&array, DBUS_TYPE_BYTE, &data, len);
    dbus_message_iter_close_container(iter, &array);
}

static void bz_dict_entry_begin(DBusMessageIter* dict, DBusMessageIter* entry, const char* key) {
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, entry);
    dbus_message_iter_append_basic(entry, DBUS_TYPE_STRING, &key);
}

static void bz_dict_append_string(DBusMessageIter* dict, const char* key, const char* value) {
    DBusMessageIter entry, variant;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, DBUS_TYPE_STRING_AS_STRING, &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &value);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static void bz_dict_append_path(DBusMessageIter* dict, const char* key, const char* value) {
    DBusMessageIter entry, variant;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(
        &entry, DBUS_TYPE_VARIANT, DBUS_TYPE_OBJECT_PATH_AS_STRING, &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_OBJECT_PATH, &value);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static void bz_dict_append_bool(DBusMessageIter* dict, const char* key, bool value) {
    DBusMessageIter entry, variant;
    dbus_bool_t v = value;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, DBUS_TYPE_BOOLEAN_AS_STRING, &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static void bz_dict_append_u16(DBusMessageIter* dict, const char* key, uint16_t value) {
    DBusMessageIter entry, variant;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, DBUS_TYPE_UINT16_AS_STRING, &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT16, &value);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static void bz_dict_append_bytes(DBusMessageIter* dict, const char* key, const uint8_t* data, int len) {
    DBusMessageIter entry, variant;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "ay", &variant);
    bz_append_bytes(&variant, data, len);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static void bz_dict_append_strings(DBusMessageIter* dict, const char* key, const char** values, int count) {
    DBusMessageIter entry, variant, array;
    bz_dict_entry_begin(dict, &entry, key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "as", &variant);
    dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING_AS_STRING, &array);
    for(int i = 0; i < count; i++) dbus_message_iter_append_basic(&array, DBUS_TYPE_STRING, &values[i]);
    dbus_message_iter_close_container(&variant, &array);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(dict, &entry);
}

static int bz_char_flags(const BzChar* chr, const char** flags) {
    int n = 0;
    uint8_t p = chr->properties, s = chr->security;
    if(p & CHAR_PROP_BROADCAST) flags[n++] = "broadcast";
    if(p & CHAR_PROP_READ) {
        if(s & ATTR_PERMISSION_AUTHEN_READ)
            flags[n++] = "encrypt-authenticated-read";
        else if(s & ATTR_PERMISSION_ENCRY_READ)
            flags[n++] = "encrypt-read";
        else
            flags[n++] = "read";
    }
    if(p & CHAR_PROP_WRITE_WITHOUT_RESP) flags[n++] = "write-without-response";
    if(p & CHAR_PROP_WRITE) {
        if(s & ATTR_PERMISSION_AUTHEN_WRITE)
            flags[n++] = "encrypt-authenticated-write";
        else if(s & ATTR_PERMISSION_ENCRY_WRITE)
            flags[n++] = "encrypt-write";
        else
            flags[n++] = "write";
    }
    if(p & CHAR_PROP_NOTIFY) flags[n++] = "notify";
    if(p & CHAR_PROP_INDICATE) flags[n++] = "indicate";
    return n;
}

/* GetManagedObjects for the GATT application. Lock held. */
static DBusMessage* bz_app_managed_objects(DBusMessage* msg) {
    DBusMessage* reply = dbus_message_new_method_return(msg);
    DBusMessageIter iter, objects;
    dbus_message_iter_init_append(reply, &iter);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{oa{sa{sv}}}", &objects);
    char path[128], parent[128];
    for(size_t i = 0; i < BZ_MAX_SERVICES; i++) {
        BzService* svc = &bz.services[i];
        if(!svc->used) continue;
        DBusMessageIter obj, ifaces, iface, props;
        const char* p = bz_service_path(svc, path, sizeof(path));
        dbus_message_iter_open_container(&objects, DBUS_TYPE_DICT_ENTRY, NULL, &obj);
        dbus_message_iter_append_basic(&obj, DBUS_TYPE_OBJECT_PATH, &p);
        dbus_message_iter_open_container(&obj, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifaces);
        bz_dict_entry_begin(&ifaces, &iface, "org.bluez.GattService1");
        dbus_message_iter_open_container(&iface, DBUS_TYPE_ARRAY, "{sv}", &props);
        bz_dict_append_string(&props, "UUID", svc->uuid);
        bz_dict_append_bool(&props, "Primary", svc->primary);
        dbus_message_iter_close_container(&iface, &props);
        dbus_message_iter_close_container(&ifaces, &iface);
        dbus_message_iter_close_container(&obj, &ifaces);
        dbus_message_iter_close_container(&objects, &obj);
    }
    for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
        BzChar* chr = &bz.chars[i];
        BzService* svc = chr->used ? bz_service_by_handle(chr->svc_handle) : NULL;
        if(!svc) continue;
        DBusMessageIter obj, ifaces, iface, props;
        const char* p = bz_char_path(chr, path, sizeof(path));
        const char* s = bz_service_path(svc, parent, sizeof(parent));
        const char* flags[8];
        int nflags = bz_char_flags(chr, flags);
        dbus_message_iter_open_container(&objects, DBUS_TYPE_DICT_ENTRY, NULL, &obj);
        dbus_message_iter_append_basic(&obj, DBUS_TYPE_OBJECT_PATH, &p);
        dbus_message_iter_open_container(&obj, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifaces);
        bz_dict_entry_begin(&ifaces, &iface, "org.bluez.GattCharacteristic1");
        dbus_message_iter_open_container(&iface, DBUS_TYPE_ARRAY, "{sv}", &props);
        bz_dict_append_string(&props, "UUID", chr->uuid);
        bz_dict_append_path(&props, "Service", s);
        bz_dict_append_strings(&props, "Flags", flags, nflags);
        dbus_message_iter_close_container(&iface, &props);
        dbus_message_iter_close_container(&ifaces, &iface);
        dbus_message_iter_close_container(&obj, &ifaces);
        dbus_message_iter_close_container(&objects, &obj);

        if(chr->has_desc) {
            char dpath[160];
            const char* d = bz_desc_path(chr, dpath, sizeof(dpath));
            const char* cpath = p;
            const char* dflags[2];
            int ndflags = 0;
            if(chr->desc_access & ATTR_ACCESS_READ_ONLY) dflags[ndflags++] = "read";
            if(chr->desc_access & ATTR_ACCESS_WRITE_REQ_ONLY) dflags[ndflags++] = "write";
            if(!ndflags) dflags[ndflags++] = "read";
            dbus_message_iter_open_container(&objects, DBUS_TYPE_DICT_ENTRY, NULL, &obj);
            dbus_message_iter_append_basic(&obj, DBUS_TYPE_OBJECT_PATH, &d);
            dbus_message_iter_open_container(&obj, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifaces);
            bz_dict_entry_begin(&ifaces, &iface, "org.bluez.GattDescriptor1");
            dbus_message_iter_open_container(&iface, DBUS_TYPE_ARRAY, "{sv}", &props);
            bz_dict_append_string(&props, "UUID", chr->desc_uuid);
            bz_dict_append_path(&props, "Characteristic", cpath);
            bz_dict_append_strings(&props, "Flags", dflags, ndflags);
            dbus_message_iter_close_container(&iface, &props);
            dbus_message_iter_close_container(&ifaces, &iface);
            dbus_message_iter_close_container(&obj, &ifaces);
            dbus_message_iter_close_container(&objects, &obj);
        }
    }
    dbus_message_iter_close_container(&iter, &objects);
    return reply;
}

static void bz_append_adv_props(DBusMessageIter* props, bool beacon) {
    if(beacon) {
        bz_dict_append_string(props, "Type", "broadcast");
        /* Raw AD structures -> ManufacturerData / ServiceData / name */
        const uint8_t* d = bz.beacon_data;
        uint8_t len = bz.beacon_len;
        for(uint8_t i = 0; i + 1 < len;) {
            uint8_t ad_len = d[i];
            if(ad_len == 0 || i + 1 + ad_len > len) break;
            uint8_t ad_type = d[i + 1];
            const uint8_t* payload = &d[i + 2];
            uint8_t plen = ad_len - 1;
            if(ad_type == 0xFF && plen >= 2) {
                DBusMessageIter entry, variant, dict, kv, inner;
                uint16_t company = payload[0] | (payload[1] << 8);
                bz_dict_entry_begin(props, &entry, "ManufacturerData");
                dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a{qv}", &variant);
                dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "{qv}", &dict);
                dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &kv);
                dbus_message_iter_append_basic(&kv, DBUS_TYPE_UINT16, &company);
                dbus_message_iter_open_container(&kv, DBUS_TYPE_VARIANT, "ay", &inner);
                bz_append_bytes(&inner, payload + 2, plen - 2);
                dbus_message_iter_close_container(&kv, &inner);
                dbus_message_iter_close_container(&dict, &kv);
                dbus_message_iter_close_container(&variant, &dict);
                dbus_message_iter_close_container(&entry, &variant);
                dbus_message_iter_close_container(props, &entry);
            } else if((ad_type == 0x09 || ad_type == 0x08) && plen) {
                char name[32];
                size_t n = plen < sizeof(name) - 1 ? plen : sizeof(name) - 1;
                memcpy(name, payload, n);
                name[n] = '\0';
                bz_dict_append_string(props, "LocalName", name);
            } else if(ad_type == 0x16 && plen >= 2) {
                DBusMessageIter entry, variant, dict, kv, inner;
                char uuid[40];
                bz_uuid16_to_str(payload[0] | (payload[1] << 8), uuid);
                const char* u = uuid;
                bz_dict_entry_begin(props, &entry, "ServiceData");
                dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a{sv}", &variant);
                dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "{sv}", &dict);
                dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &kv);
                dbus_message_iter_append_basic(&kv, DBUS_TYPE_STRING, &u);
                dbus_message_iter_open_container(&kv, DBUS_TYPE_VARIANT, "ay", &inner);
                bz_append_bytes(&inner, payload + 2, plen - 2);
                dbus_message_iter_close_container(&kv, &inner);
                dbus_message_iter_close_container(&dict, &kv);
                dbus_message_iter_close_container(&variant, &dict);
                dbus_message_iter_close_container(&entry, &variant);
                dbus_message_iter_close_container(props, &entry);
            }
            i += 1 + ad_len;
        }
        if(bz.beacon_config_set) {
            uint16_t min_ms = bz.beacon_config.min_adv_interval_ms;
            uint16_t max_ms = bz.beacon_config.max_adv_interval_ms;
            if(min_ms) {
                DBusMessageIter entry, variant;
                uint32_t v = min_ms;
                bz_dict_entry_begin(props, &entry, "MinInterval");
                dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "u", &variant);
                dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &v);
                dbus_message_iter_close_container(&entry, &variant);
                dbus_message_iter_close_container(props, &entry);
            }
            if(max_ms) {
                DBusMessageIter entry, variant;
                uint32_t v = max_ms;
                bz_dict_entry_begin(props, &entry, "MaxInterval");
                dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "u", &variant);
                dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &v);
                dbus_message_iter_close_container(&entry, &variant);
                dbus_message_iter_close_container(props, &entry);
            }
        }
        return;
    }

    bz_dict_append_string(props, "Type", "peripheral");
    char uuid[40];
    if(bz.config.adv_service.UUID_Type == UUID_TYPE_16) {
        bz_uuid16_to_str(bz.config.adv_service.Service_UUID_16, uuid);
    } else {
        bz_uuid128_to_str(bz.config.adv_service.Service_UUID_128, uuid);
    }
    const char* uuids[1] = {uuid};
    bz_dict_append_strings(props, "ServiceUUIDs", uuids, 1);
    /* adv_name starts with the AD type byte */
    const char* name = bz.config.adv_name[0] < ' ' ? bz.config.adv_name + 1 : bz.config.adv_name;
    bz_dict_append_string(props, "LocalName", name);
    if(bz.config.appearance_char) bz_dict_append_u16(props, "Appearance", bz.config.appearance_char);
    bz_dict_append_bool(props, "Discoverable", true);
    if(bz.config.mfg_data_len >= 2) {
        DBusMessageIter entry, variant, dict, kv, inner;
        uint16_t company = bz.config.mfg_data[0] | (bz.config.mfg_data[1] << 8);
        bz_dict_entry_begin(props, &entry, "ManufacturerData");
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a{qv}", &variant);
        dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "{qv}", &dict);
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &kv);
        dbus_message_iter_append_basic(&kv, DBUS_TYPE_UINT16, &company);
        dbus_message_iter_open_container(&kv, DBUS_TYPE_VARIANT, "ay", &inner);
        bz_append_bytes(&inner, bz.config.mfg_data + 2, bz.config.mfg_data_len - 2);
        dbus_message_iter_close_container(&kv, &inner);
        dbus_message_iter_close_container(&dict, &kv);
        dbus_message_iter_close_container(&variant, &dict);
        dbus_message_iter_close_container(&entry, &variant);
        dbus_message_iter_close_container(props, &entry);
    }
}

static DBusMessage* bz_adv_managed_objects(DBusMessage* msg, bool beacon) {
    DBusMessage* reply = dbus_message_new_method_return(msg);
    DBusMessageIter iter, objects, obj, ifaces, iface, props;
    const char* path = beacon ? BZ_BEACON_PATH : BZ_ADV_PATH;
    dbus_message_iter_init_append(reply, &iter);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{oa{sa{sv}}}", &objects);
    dbus_message_iter_open_container(&objects, DBUS_TYPE_DICT_ENTRY, NULL, &obj);
    dbus_message_iter_append_basic(&obj, DBUS_TYPE_OBJECT_PATH, &path);
    dbus_message_iter_open_container(&obj, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifaces);
    bz_dict_entry_begin(&ifaces, &iface, "org.bluez.LEAdvertisement1");
    dbus_message_iter_open_container(&iface, DBUS_TYPE_ARRAY, "{sv}", &props);
    bz_append_adv_props(&props, beacon);
    dbus_message_iter_close_container(&iface, &props);
    dbus_message_iter_close_container(&ifaces, &iface);
    dbus_message_iter_close_container(&obj, &ifaces);
    dbus_message_iter_close_container(&objects, &obj);
    dbus_message_iter_close_container(&iter, &objects);
    return reply;
}

static DBusMessage* bz_adv_get_all(DBusMessage* msg, bool beacon) {
    DBusMessage* reply = dbus_message_new_method_return(msg);
    DBusMessageIter iter, props;
    dbus_message_iter_init_append(reply, &iter);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &props);
    bz_append_adv_props(&props, beacon);
    dbus_message_iter_close_container(&iter, &props);
    return reply;
}

static void bz_emit_value_changed(BzChar* chr, const uint8_t* data, uint16_t len) {
    char path[128];
    bz_char_path(chr, path, sizeof(path));
    DBusMessage* signal = dbus_message_new_signal(
        path, "org.freedesktop.DBus.Properties", "PropertiesChanged");
    DBusMessageIter iter, dict, invalidated;
    const char* iface = "org.bluez.GattCharacteristic1";
    dbus_message_iter_init_append(signal, &iter);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &dict);
    bz_dict_append_bytes(&dict, "Value", data, len);
    dbus_message_iter_close_container(&iter, &dict);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "s", &invalidated);
    dbus_message_iter_close_container(&iter, &invalidated);
    dbus_connection_send(bz.conn, signal, NULL); /* bluez thread only (out queue) */
    dbus_message_unref(signal);
}

/* Parse the "mtu" and "offset" options of ReadValue/WriteValue. */
static void bz_parse_options(DBusMessageIter* iter, uint16_t* offset) {
    if(dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_ARRAY) return;
    DBusMessageIter dict;
    dbus_message_iter_recurse(iter, &dict);
    while(dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter entry, variant;
        const char* key = NULL;
        dbus_message_iter_recurse(&dict, &entry);
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &variant);
        if(key && strcmp(key, "offset") == 0 &&
           dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_UINT16) {
            dbus_message_iter_get_basic(&variant, offset);
        } else if(
            key && strcmp(key, "mtu") == 0 &&
            dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_UINT16) {
            uint16_t mtu = 0;
            dbus_message_iter_get_basic(&variant, &mtu);
            if(mtu && mtu != bz.mtu) {
                bz.mtu = mtu;
                bz_push_gap_event_locked(GapEventTypeUpdateMTU, mtu - 3);
            }
        }
        dbus_message_iter_next(&dict);
    }
}

static BzChar* bz_char_by_path(const char* path, bool* is_desc) {
    char p[160];
    *is_desc = false;
    for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
        BzChar* chr = &bz.chars[i];
        if(!chr->used) continue;
        if(strcmp(bz_char_path(chr, p, sizeof(p)), path) == 0) return chr;
        if(chr->has_desc && strcmp(bz_desc_path(chr, p, sizeof(p)), path) == 0) {
            *is_desc = true;
            return chr;
        }
    }
    return NULL;
}

static DBusMessage* bz_handle_gatt_call(DBusMessage* msg, const char* path, const char* member) {
    bool is_desc = false;
    BzChar* chr = bz_char_by_path(path, &is_desc);
    if(!chr) return dbus_message_new_error(msg, "org.bluez.Error.Failed", "no such attribute");
    DBusMessageIter iter;
    dbus_message_iter_init(msg, &iter);

    if(strcmp(member, "ReadValue") == 0) {
        uint16_t offset = 0;
        bz_parse_options(&iter, &offset);
        const uint8_t* data = is_desc ? chr->desc_value : chr->value;
        uint16_t len = is_desc ? chr->desc_len : chr->value_len;
        if(offset > len) offset = len;
        DBusMessage* reply = dbus_message_new_method_return(msg);
        DBusMessageIter out;
        dbus_message_iter_init_append(reply, &out);
        bz_append_bytes(&out, data + offset, len - offset);
        return reply;
    } else if(strcmp(member, "WriteValue") == 0) {
        const uint8_t* data = NULL;
        int len = 0;
        if(dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_ARRAY) {
            DBusMessageIter array;
            dbus_message_iter_recurse(&iter, &array);
            dbus_message_iter_get_fixed_array(&array, &data, &len);
        }
        dbus_message_iter_next(&iter);
        uint16_t offset = 0;
        bz_parse_options(&iter, &offset);
        if(is_desc) {
            if(offset + len <= (int)sizeof(chr->desc_value)) {
                memcpy(chr->desc_value + offset, data, len);
                chr->desc_len = offset + len;
            }
            bz_push_attr_modified_locked(chr->desc_handle, data, len);
        } else {
            if(offset + len <= BZ_VALUE_MAX) {
                memcpy(chr->value + offset, data, len);
                if(chr->is_variable || offset + len > chr->value_len) chr->value_len = offset + len;
            }
            bz_push_attr_modified_locked(chr->handle + 1, data, len);
        }
        return dbus_message_new_method_return(msg);
    } else if(strcmp(member, "StartNotify") == 0 || strcmp(member, "StopNotify") == 0) {
        bool start = member[2] == 'a';
        chr->notifying = start;
        uint8_t cccd[2] = {0, 0};
        if(start) cccd[0] = (chr->properties & CHAR_PROP_INDICATE) ? 0x02 : 0x01;
        bz_push_attr_modified_locked(chr->handle + 2, cccd, sizeof(cccd));
        return dbus_message_new_method_return(msg);
    } else if(strcmp(member, "Confirm") == 0) {
        if(chr->indicate_pending) {
            chr->indicate_pending = false;
            bz_push_confirmation_locked();
        }
        return NULL; /* no reply expected */
    }
    return dbus_message_new_error(msg, "org.bluez.Error.NotSupported", member);
}

static DBusMessage* bz_handle_agent_call(DBusMessage* msg, const char* member, bool* deferred) {
    *deferred = false;
    if(strcmp(member, "DisplayPasskey") == 0) {
        const char* device = NULL;
        uint32_t passkey = 0;
        uint16_t entered = 0;
        dbus_message_get_args(
            msg, NULL, DBUS_TYPE_OBJECT_PATH, &device, DBUS_TYPE_UINT32, &passkey,
            DBUS_TYPE_UINT16, &entered, DBUS_TYPE_INVALID);
        if(entered == 0) bz_push_gap_event_locked(GapEventTypePinCodeShow, passkey);
        return dbus_message_new_method_return(msg);
    } else if(strcmp(member, "RequestConfirmation") == 0) {
        const char* device = NULL;
        uint32_t passkey = 0;
        dbus_message_get_args(
            msg, NULL, DBUS_TYPE_OBJECT_PATH, &device, DBUS_TYPE_UINT32, &passkey, DBUS_TYPE_INVALID);
        BzEvent* event = calloc(1, sizeof(BzEvent));
        event->type = BzEventPairingConfirm;
        event->gap.type = GapEventTypePinCodeVerify;
        event->gap.data.pin_code = passkey;
        event->pending = dbus_message_ref(msg);
        bz_push_event_locked(event);
        *deferred = true;
        return NULL;
    } else if(
        strcmp(member, "RequestAuthorization") == 0 || strcmp(member, "AuthorizeService") == 0 ||
        strcmp(member, "Release") == 0 || strcmp(member, "Cancel") == 0) {
        return dbus_message_new_method_return(msg);
    }
    return dbus_message_new_error(msg, "org.bluez.Error.Rejected", "not supported");
}

static DBusHandlerResult bz_object_handler(DBusConnection* conn, DBusMessage* msg, void* data) {
    UNUSED(data);
    if(dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char* path = dbus_message_get_path(msg);
    const char* iface = dbus_message_get_interface(msg);
    const char* member = dbus_message_get_member(msg);
    if(!path || !member) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

    DBusMessage* reply = NULL;
    bool deferred = false;
    bz_lock();
    if(iface && strcmp(iface, "org.freedesktop.DBus.ObjectManager") == 0 &&
       strcmp(member, "GetManagedObjects") == 0) {
        if(strcmp(path, BZ_APP_PATH) == 0) {
            reply = bz_app_managed_objects(msg);
        } else if(strcmp(path, BZ_ADV_PATH) == 0) {
            reply = bz_adv_managed_objects(msg, false);
        } else if(strcmp(path, BZ_BEACON_PATH) == 0) {
            reply = bz_adv_managed_objects(msg, true);
        }
    } else if(
        iface && strcmp(iface, "org.freedesktop.DBus.Properties") == 0 &&
        strcmp(member, "GetAll") == 0 &&
        (strcmp(path, BZ_ADV_PATH) == 0 || strcmp(path, BZ_BEACON_PATH) == 0)) {
        reply = bz_adv_get_all(msg, strcmp(path, BZ_BEACON_PATH) == 0);
    } else if(iface && strcmp(iface, "org.bluez.LEAdvertisement1") == 0) {
        if(strcmp(member, "Release") == 0) {
            if(strcmp(path, BZ_ADV_PATH) == 0) bz.adv_registered = false;
            if(strcmp(path, BZ_BEACON_PATH) == 0) bz.beacon_registered = false;
        }
        reply = dbus_message_new_method_return(msg);
    } else if(iface && strcmp(iface, "org.bluez.Agent1") == 0) {
        reply = bz_handle_agent_call(msg, member, &deferred);
    } else if(
        iface && (strcmp(iface, "org.bluez.GattCharacteristic1") == 0 ||
                  strcmp(iface, "org.bluez.GattDescriptor1") == 0)) {
        reply = bz_handle_gatt_call(msg, path, member);
        if(!reply && strcmp(member, "Confirm") == 0) deferred = true;
    }
    bz_unlock();

    if(!reply && !deferred) {
        reply = dbus_message_new_error(msg, "org.freedesktop.DBus.Error.UnknownMethod", member);
    }
    if(reply) {
        if(!dbus_message_get_no_reply(msg)) dbus_connection_send(conn, reply, NULL);
        dbus_message_unref(reply);
    }
    return DBUS_HANDLER_RESULT_HANDLED;
}

/* Call from the bluez thread, returns true on success. BlueZ calls back
 * into us before it answers RegisterApplication (GetManagedObjects) and
 * RegisterAdvertisement (GetAll), so keep dispatching while we wait. */
static bool bz_call(DBusMessage* call, DBusMessage** reply_out) {
    DBusPendingCall* pending = NULL;
    bool sent = dbus_connection_send_with_reply(bz.conn, call, &pending, 5000) && pending;
    dbus_message_unref(call);
    if(!sent) return false;
    while(!dbus_pending_call_get_completed(pending)) {
        if(!dbus_connection_read_write_dispatch(bz.conn, 10)) break;
    }
    DBusMessage* reply = dbus_pending_call_steal_reply(pending);
    dbus_pending_call_unref(pending);
    if(!reply) return false;
    if(dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_ERROR) {
        const char* text = NULL;
        dbus_message_get_args(reply, NULL, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
        BZ_LOG("%s: %s", dbus_message_get_error_name(reply), text ? text : "");
        dbus_message_unref(reply);
        return false;
    }
    if(reply_out) {
        *reply_out = reply;
    } else {
        dbus_message_unref(reply);
    }
    return true;
}

static bool bz_set_adapter_bool(const char* property, bool value) {
    DBusMessage* call = dbus_message_new_method_call(
        "org.bluez", bz.adapter, "org.freedesktop.DBus.Properties", "Set");
    DBusMessageIter iter, variant;
    const char* iface = "org.bluez.Adapter1";
    dbus_bool_t v = value;
    dbus_message_iter_init_append(call, &iter);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &property);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, DBUS_TYPE_BOOLEAN_AS_STRING, &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
    dbus_message_iter_close_container(&iter, &variant);
    return bz_call(call, NULL);
}

static bool bz_register_object(const char* manager_iface, const char* method, const char* path, const char* extra) {
    DBusMessage* call = dbus_message_new_method_call("org.bluez", bz.adapter, manager_iface, method);
    DBusMessageIter iter, dict;
    dbus_message_iter_init_append(call, &iter);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_OBJECT_PATH, &path);
    if(extra) {
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &extra);
    } else if(strcmp(method, "UnregisterApplication") != 0 && strcmp(method, "UnregisterAdvertisement") != 0) {
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &dict);
        dbus_message_iter_close_container(&iter, &dict);
    }
    return bz_call(call, NULL);
}

static void bz_register_agent(void) {
    const char* capability = "NoInputNoOutput";
    if(bz.config.pairing_method == GapPairingPinCodeShow) capability = "DisplayOnly";
    if(bz.config.pairing_method == GapPairingPinCodeVerifyYesNo) capability = "DisplayYesNo";
    const char* path = BZ_AGENT_PATH;
    if(bz.agent_registered) {
        DBusMessage* call = dbus_message_new_method_call(
            "org.bluez", "/org/bluez", "org.bluez.AgentManager1", "UnregisterAgent");
        dbus_message_append_args(call, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        bz_call(call, NULL);
        bz.agent_registered = false;
    }
    DBusMessage* call = dbus_message_new_method_call(
        "org.bluez", "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent");
    dbus_message_append_args(
        call, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_STRING, &capability, DBUS_TYPE_INVALID);
    if(bz_call(call, NULL)) {
        bz.agent_registered = true;
        call = dbus_message_new_method_call(
            "org.bluez", "/org/bluez", "org.bluez.AgentManager1", "RequestDefaultAgent");
        dbus_message_append_args(call, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        bz_call(call, NULL);
    }
}

static void bz_disconnect_device(void) {
    if(!bz.device[0]) return;
    DBusMessage* call =
        dbus_message_new_method_call("org.bluez", bz.device, "org.bluez.Device1", "Disconnect");
    bz_call(call, NULL);
}

/* Bring BlueZ in line with what the furi side wants. bluez thread only. */
static void bz_apply_state(void) {
    bz_lock();
    bool dirty = bz.app_dirty;
    bool want_adv = bz.want_adv && bz.config_set && !atomic_load(&bz.connected);
    bool want_beacon = bz.want_beacon;
    bool config_set = bz.config_set;
    bz.commands_pending = false;
    bz_unlock();

    if(!atomic_load(&bz.adapter_ok)) return;

    if(dirty && config_set) {
        if(bz.app_registered) {
            bz_register_object("org.bluez.GattManager1", "UnregisterApplication", BZ_APP_PATH, NULL);
            bz.app_registered = false;
        }
        bz_lock();
        bz.app_dirty = false;
        bool any = false;
        for(size_t i = 0; i < BZ_MAX_SERVICES; i++) any |= bz.services[i].used;
        bz_unlock();
        if(any) {
            bz.app_registered =
                bz_register_object("org.bluez.GattManager1", "RegisterApplication", BZ_APP_PATH, NULL);
            if(!bz.app_registered) BZ_LOG("GATT application rejected by BlueZ");
        }
    }

    if(want_adv && !bz.adv_registered) {
        bz.adv_registered = bz_register_object(
            "org.bluez.LEAdvertisingManager1", "RegisterAdvertisement", BZ_ADV_PATH, NULL);
        bz_lock();
        if(bz.adv_registered) {
            atomic_store(&bz.state, GapStateAdvFast);
            bz_push_gap_event_locked(GapEventTypeStartAdvertising, 0);
        } else {
            atomic_store(&bz.state, GapStateIdle);
        }
        bz_unlock();
    } else if(!want_adv && bz.adv_registered) {
        bz_register_object(
            "org.bluez.LEAdvertisingManager1", "UnregisterAdvertisement", BZ_ADV_PATH, NULL);
        bz.adv_registered = false;
        bz_lock();
        if(!atomic_load(&bz.connected)) {
            atomic_store(&bz.state, GapStateIdle);
            bz_push_gap_event_locked(GapEventTypeStopAdvertising, 0);
        }
        bz_unlock();
    } else if(!want_adv && !bz.adv_registered && !atomic_load(&bz.connected)) {
        int state = atomic_load(&bz.state);
        if(state == GapStateStartingAdv) atomic_store(&bz.state, GapStateIdle);
    }

    if(want_beacon && !bz.beacon_registered) {
        bz.beacon_registered = bz_register_object(
            "org.bluez.LEAdvertisingManager1", "RegisterAdvertisement", BZ_BEACON_PATH, NULL);
        atomic_store(
            &bz.beacon_state,
            bz.beacon_registered ? GapExtraBeaconStateStarted : GapExtraBeaconStateStopped);
        bz_lock();
        bz_push_gap_event_locked(
            bz.beacon_registered ? GapEventTypeBeaconStart : GapEventTypeBeaconStop, 0);
        bz_unlock();
    } else if(!want_beacon && bz.beacon_registered) {
        bz_register_object(
            "org.bluez.LEAdvertisingManager1", "UnregisterAdvertisement", BZ_BEACON_PATH, NULL);
        bz.beacon_registered = false;
        atomic_store(&bz.beacon_state, GapExtraBeaconStateStopped);
        bz_lock();
        bz_push_gap_event_locked(GapEventTypeBeaconStop, 0);
        bz_unlock();
    }
}

/* Device1.Connected changes on our adapter. */
static DBusHandlerResult bz_signal_filter(DBusConnection* conn, DBusMessage* msg, void* data) {
    UNUSED(conn);
    UNUSED(data);
    if(!dbus_message_is_signal(msg, "org.freedesktop.DBus.Properties", "PropertiesChanged"))
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char* path = dbus_message_get_path(msg);
    if(!path || strncmp(path, bz.adapter, strlen(bz.adapter)) != 0 || path[strlen(bz.adapter)] != '/')
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    DBusMessageIter iter, dict;
    const char* iface = NULL;
    dbus_message_iter_init(msg, &iter);
    if(dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_STRING)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    dbus_message_iter_get_basic(&iter, &iface);
    if(strcmp(iface, "org.bluez.Device1") != 0) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    dbus_message_iter_next(&iter);
    dbus_message_iter_recurse(&iter, &dict);
    while(dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter entry, variant;
        const char* key = NULL;
        dbus_message_iter_recurse(&dict, &entry);
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &variant);
        if(strcmp(key, "Connected") == 0 &&
           dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_BOOLEAN) {
            dbus_bool_t connected = false;
            dbus_message_iter_get_basic(&variant, &connected);
            bz_lock();
            /* Other devices (headphones, keyboards) share the adapter. A
             * central connecting to us does so while our connectable
             * advertisement is up; any other connection is not our peer.
             * Disconnects only count for the peer we adopted. */
            if(connected && !atomic_load(&bz.connected) && bz.adv_registered) {
                snprintf(bz.device, sizeof(bz.device), "%s", path);
                atomic_store(&bz.connected, true);
                atomic_store(&bz.state, GapStateConnected);
                bz.mtu = 23;
                bz_push_gap_event_locked(GapEventTypeConnected, 0);
                bz.commands_pending = true; /* drop the advertisement */
            } else if(!connected && atomic_load(&bz.connected) && strcmp(bz.device, path) == 0) {
                atomic_store(&bz.connected, false);
                bz.device[0] = '\0';
                for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
                    bz.chars[i].notifying = false;
                    bz.chars[i].indicate_pending = false;
                }
                /* like gap.c: advertise again unless stop_advertising was asked */
                atomic_store(&bz.state, bz.want_adv ? GapStateStartingAdv : GapStateIdle);
                bz_push_gap_event_locked(GapEventTypeDisconnected, 0);
                bz.commands_pending = true;
            }
            bz_unlock();
        }
        dbus_message_iter_next(&dict);
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void bz_drain_out(void) {
    BzOut* out;
    while((out = bz_pop_out()) != NULL) {
        switch(out->type) {
        case BzOutValue:
            if(out->chr < BZ_MAX_CHARS && atomic_load(&bz.connected))
                bz_emit_value_changed(&bz.chars[out->chr], out->data, out->len);
            break;
        case BzOutDisconnect:
            if(bz.device[0]) {
                DBusMessage* call = dbus_message_new_method_call(
                    "org.bluez", bz.device, "org.bluez.Device1", "Disconnect");
                dbus_connection_send(bz.conn, call, NULL);
                dbus_message_unref(call);
            }
            break;
        case BzOutReply: {
            DBusMessage* reply =
                out->accept ?
                    dbus_message_new_method_return(out->pending) :
                    dbus_message_new_error(out->pending, "org.bluez.Error.Rejected", "rejected");
            dbus_connection_send(bz.conn, reply, NULL);
            dbus_message_unref(reply);
            dbus_message_unref(out->pending);
            break;
        }
        }
        free(out);
    }
}

static void* bz_thread(void* arg) {
    UNUSED(arg);
    bz_on_bluez_thread = true;
    DBusError err;
    dbus_error_init(&err);
    bz.conn = dbus_bus_get_private(DBUS_BUS_SYSTEM, &err);
    if(!bz.conn) {
        dbus_error_free(&err);
        atomic_store(&bz.thread_running, false);
        return NULL;
    }
    dbus_connection_set_exit_on_disconnect(bz.conn, false);

    static const DBusObjectPathVTable vtable = {.message_function = bz_object_handler};
    dbus_connection_register_fallback(bz.conn, BZ_ROOT, &vtable, NULL);
    dbus_connection_add_filter(bz.conn, bz_signal_filter, NULL, NULL);
    dbus_bus_add_match(
        bz.conn,
        "type='signal',sender='org.bluez',interface='org.freedesktop.DBus.Properties',"
        "member='PropertiesChanged',arg0='org.bluez.Device1'",
        NULL);

    /* Adapter present and powered? */
    if(bz_set_adapter_bool("Powered", true)) {
        bz_set_adapter_bool("Pairable", true);
        atomic_store(&bz.adapter_ok, true);
    }
    atomic_store(&bz.thread_running, true);

    bool last_config = false;
    while(atomic_load(&bz.thread_running)) {
        if(!dbus_connection_read_write_dispatch(bz.conn, 5)) {
            BZ_LOG("lost the system bus, Bluetooth stopped");
            atomic_store(&bz.adapter_ok, false);
            break;
        }
        bz_drain_out();
        if(!atomic_load(&bz.adapter_ok)) continue;

        bz_lock();
        bool config_changed = bz.config_set && !last_config;
        last_config = bz.config_set;
        bool pending = bz.commands_pending;
        /* indications without Confirm support: ack after 300 ms */
        uint64_t now = cp0_time_us();
        for(size_t i = 0; i < BZ_MAX_CHARS; i++) {
            BzChar* chr = &bz.chars[i];
            if(chr->used && chr->indicate_pending && now - chr->indicate_sent_us > 300000) {
                chr->indicate_pending = false;
                bz_push_confirmation_locked();
            }
        }
        bz_unlock();

        if(config_changed) {
            /* The name goes out as the advertisement's LocalName only; the
             * adapter alias is system-wide and persistent, so leave it. */
            bz_register_agent();
        }
        if(pending || config_changed) bz_apply_state();
    }
    dbus_connection_close(bz.conn);
    dbus_connection_unref(bz.conn);
    bz.conn = NULL;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* furi side: event delivery thread                                    */
/* ------------------------------------------------------------------ */

static BzEvent* bz_pop_event(void) {
    BzEvent* event = NULL;
    bz_lock();
    if(bz.ev_tail != bz.ev_head) {
        event = bz.events[bz.ev_tail];
        bz.ev_tail = (bz.ev_tail + 1) % BZ_EVENT_QUEUE;
    }
    bz_unlock();
    return event;
}

static void bz_dispatch_aci(uint16_t ecode, const void* payload, size_t payload_len) {
    uint8_t buffer[sizeof(hci_uart_pckt) + sizeof(hci_event_pckt) + sizeof(evt_blecore_aci) +
                   sizeof(aci_gatt_attribute_modified_event_rp0)];
    memset(buffer, 0, sizeof(buffer));
    hci_uart_pckt* uart = (hci_uart_pckt*)buffer;
    uart->type = HCI_EVENT_PKT_TYPE;
    hci_event_pckt* event = (hci_event_pckt*)uart->data;
    event->evt = HCI_VENDOR_SPECIFIC_DEBUG_EVT_CODE;
    event->plen = (uint8_t)(2 + payload_len);
    evt_blecore_aci* aci = (evt_blecore_aci*)event->data;
    aci->ecode = ecode;
    memcpy(aci->data, payload, payload_len);
    ble_event_dispatcher_process_event(buffer);
}

static int32_t bz_gap_thread(void* context) {
    UNUSED(context);
    while(!atomic_load(&bz.gap_thread_stop)) {
        BzEvent* event = bz_pop_event();
        if(!event) {
            furi_delay_tick(2);
            continue;
        }
        switch(event->type) {
        case BzEventAttributeModified: {
            aci_gatt_attribute_modified_event_rp0 modified;
            memset(&modified, 0, sizeof(modified));
            modified.Connection_Handle = 0;
            modified.Attr_Handle = event->attr_handle;
            modified.Offset = 0;
            uint16_t len = event->len > sizeof(modified.Attr_Data) ? sizeof(modified.Attr_Data) :
                                                                     event->len;
            modified.Attr_Data_Length = len;
            memcpy(modified.Attr_Data, event->data, len);
            bz_dispatch_aci(ACI_GATT_ATTRIBUTE_MODIFIED_VSEVT_CODE, &modified, sizeof(modified));
            break;
        }
        case BzEventServerConfirmation: {
            aci_gatt_server_confirmation_event_rp0 confirmation = {.Connection_Handle = 0};
            bz_dispatch_aci(
                ACI_GATT_SERVER_CONFIRMATION_VSEVT_CODE, &confirmation, sizeof(confirmation));
            break;
        }
        case BzEventGap:
            if(bz.callback) bz.callback(event->gap, bz.callback_context);
            break;
        case BzEventPairingConfirm: {
            bool accept = bz.callback ? bz.callback(event->gap, bz.callback_context) : false;
            bz_lock();
            size_t before = bz.out_head;
            bz_push_out_locked(BzOutReply, 0, NULL, 0);
            if(bz.out_head != before) {
                bz.out[before]->pending = event->pending;
                bz.out[before]->accept = accept;
            } else {
                bz.leaked_replies++; /* queue full: BlueZ times the call out */
            }
            bz_unlock();
            break;
        }
        }
        free(event);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Public: radio start (furi_hal_bt) and GAP API                       */
/* ------------------------------------------------------------------ */

static unsigned long bz_pthread;

bool cp0_bluez_start(void) {
    const char* env = getenv("POCKETRF_BT");
    if(env && strcmp(env, "0") == 0) return false;
    if(!bz.lock_ready) {
        pthread_mutex_init(&bz.lock, NULL);
        bz.lock_ready = true;
    }
    if(atomic_load(&bz.thread_running)) return atomic_load(&bz.adapter_ok);
    const char* adapter = getenv("POCKETRF_BT_ADAPTER");
    snprintf(bz.adapter, sizeof(bz.adapter), "%s", adapter ? adapter : "/org/bluez/hci0");
    dbus_threads_init_default();
    atomic_store(&bz.thread_running, true);
    if(!cp0_pthread_start(bz_thread, NULL, false, &bz_pthread)) {
        atomic_store(&bz.thread_running, false);
        return false;
    }
    /* wait for the adapter check (a few hundred ms at most) */
    for(int i = 0; i < 300 && atomic_load(&bz.thread_running) && !atomic_load(&bz.adapter_ok); i++) {
        furi_delay_ms(10);
    }
    if(!atomic_load(&bz.adapter_ok)) {
        FURI_LOG_W(TAG, "BlueZ adapter %s unavailable", bz.adapter);
        return false;
    }
    if(!bz.gap_thread) {
        bz.gap_thread = furi_thread_alloc_ex("BleGap", 2048, bz_gap_thread, NULL);
        furi_thread_set_priority(bz.gap_thread, FuriThreadPriorityHigh);
        furi_thread_start(bz.gap_thread);
    }
    FURI_LOG_I(TAG, "BlueZ ready on %s", bz.adapter);
    return true;
}

bool cp0_bluez_is_ready(void) {
    return atomic_load(&bz.adapter_ok);
}

/* Drop profile state between apps (stack reset on the Flipper). */
void cp0_bluez_reset(void) {
    if(!bz.lock_ready) return;
    bz_lock();
    bz.want_adv = false;
    if(atomic_load(&bz.connected)) bz.commands_pending = true;
    bz_unlock();
    /* the bluez thread disconnects and unregisters below */
}

uint16_t cp0_bluez_mtu(void) {
    return bz.mtu;
}

static bool bz_gap_inited;

bool gap_init(
    GapConfig* config,
    const GapRootSecurityKeys* root_keys,
    GapEventCallback on_event_cb,
    void* context) {
    UNUSED(root_keys);
    if(!cp0_bluez_is_ready()) return false;
    ble_event_dispatcher_init();
    bz_gap_inited = true;
    bz_lock();
    bz.config = *config;
    bz.config_set = true;
    bz.callback = on_event_cb;
    bz.callback_context = context;
    atomic_store(&bz.state, GapStateIdle);
    bz.app_dirty = true;
    bz.commands_pending = true;
    bz_unlock();
    return true;
}

void gap_start_advertising(void) {
    bz_lock();
    bz.want_adv = true;
    if(atomic_load(&bz.state) == GapStateIdle) atomic_store(&bz.state, GapStateStartingAdv);
    bz.commands_pending = true;
    bz_unlock();
}

void gap_stop_advertising(void) {
    bz_lock();
    bz.want_adv = false;
    bz.commands_pending = true;
    /* Flipper semantics: stopping also drops the link */
    if(atomic_load(&bz.connected)) bz_push_out_locked(BzOutDisconnect, 0, NULL, 0);
    bz_unlock();
    /* furi_hal_bt_stop_advertising() waits for the state to drop */
    for(int i = 0; i < 300 && atomic_load(&bz.state) > GapStateIdle; i++) {
        furi_delay_ms(10);
    }
    if(atomic_load(&bz.state) > GapStateIdle && !atomic_load(&bz.connected)) {
        atomic_store(&bz.state, GapStateIdle);
    }
}

GapState gap_get_state(void) {
    return atomic_load(&bz.state);
}

void gap_thread_stop(void) {
    if(bz_gap_inited) {
        /* profile services have unregistered their handlers by now */
        ble_event_dispatcher_reset();
        bz_gap_inited = false;
    }
    bz_lock();
    bz.config_set = false;
    bz.callback = NULL;
    bz.want_adv = false;
    bz.commands_pending = true;
    atomic_store(&bz.state, GapStateUninitialized);
    bz_unlock();
}

void gap_emit_ble_beacon_status_event(bool active) {
    bz_lock();
    bz_push_gap_event_locked(active ? GapEventTypeBeaconStart : GapEventTypeBeaconStop, 0);
    bz_unlock();
}

/* Unregister everything BlueZ holds for us (profile change). */
void cp0_bluez_clear_gatt(void) {
    bz_lock();
    for(size_t i = 0; i < BZ_MAX_SERVICES; i++) bz.services[i].used = false;
    for(size_t i = 0; i < BZ_MAX_CHARS; i++) bz.chars[i].used = false;
    bz.next_handle = 1;
    bz.app_dirty = true;
    bz.commands_pending = true;
    bz_unlock();
    (void)bz_disconnect_device;
}

/* ---- extra beacon ---- */

void gap_extra_beacon_init(void) {
    atomic_store(&bz.beacon_state, GapExtraBeaconStateStopped);
}

GapExtraBeaconState gap_extra_beacon_get_state(void) {
    return atomic_load(&bz.beacon_state);
}

bool gap_extra_beacon_start(void) {
    if(!cp0_bluez_is_ready() || !bz.beacon_len) return false;
    bz_lock();
    bz.want_beacon = true;
    bz.commands_pending = true;
    bz_unlock();
    return true;
}

bool gap_extra_beacon_stop(void) {
    bz_lock();
    bz.want_beacon = false;
    bz.commands_pending = true;
    bz_unlock();
    return true;
}

bool gap_extra_beacon_set_config(const GapExtraBeaconConfig* config) {
    if(!bz.lock_ready) return false;
    bz_lock();
    bz.beacon_config = *config;
    bz.beacon_config_set = true;
    bz_unlock();
    return true;
}

const GapExtraBeaconConfig* gap_extra_beacon_get_config(void) {
    return bz.beacon_config_set ? &bz.beacon_config : NULL;
}

bool gap_extra_beacon_set_data(const uint8_t* data, uint8_t length) {
    if(length > EXTRA_BEACON_MAX_DATA_SIZE || !bz.lock_ready) return false;
    bz_lock();
    memcpy(bz.beacon_data, data, length);
    bz.beacon_len = length;
    if(bz.beacon_registered) {
        /* re-register so BlueZ picks up the new data */
        bz.beacon_registered = false;
        bz.want_beacon = true;
    }
    bz.commands_pending = true;
    bz_unlock();
    return true;
}

uint8_t gap_extra_beacon_get_data(uint8_t* data) {
    memcpy(data, bz.beacon_data, bz.beacon_len);
    return bz.beacon_len;
}

/* Events no service claimed (gap.c handles them on the Flipper); the GAP
 * side here is fed from BlueZ signals instead. */
BleEventFlowStatus ble_event_app_notification(void* pckt) {
    UNUSED(pckt);
    return BleEventFlowEnable;
}
