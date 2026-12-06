/* Minimal BlueZ stand-in for testing the BLE backend without a radio.
 *
 * Owns org.bluez on a private bus, accepts the adapter, agent, GATT
 * application and advertisement calls the way bluetoothd does (including the
 * GetManagedObjects / GetAll call-backs before replying), then plays a phone:
 * connects, subscribes to the serial TX characteristic, writes an RPC ping
 * request to RX and waits for the ping response.
 *
 *   dbus-daemon --session --print-address --fork  ->  DBUS_SYSTEM_BUS_ADDRESS
 *   bluez_mock & pocketrf
 *
 * Exits 0 when the ping response arrives, 1 otherwise. */
#include <dbus/dbus.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ADAPTER "/org/bluez/hci0"
#define DEVICE  ADAPTER "/dev_AA_BB_CC_DD_EE_FF"
#define TX_UUID "19ed82ae-ed21-4c9d-4145-228e61fe0000"
#define RX_UUID "19ed82ae-ed21-4c9d-4145-228e62fe0000"

static DBusConnection* conn;
static char app_owner[128];
static char tx_path[160], rx_path[160];
static bool app_ok, adv_ok, got_pong;
#define REPORT_UUID "00002a4d-0000-1000-8000-00805f9b34fb"
static char report_paths[8][160];
static int report_count, registrations, report_values;
static int64_t t_ready;

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void reply_empty(DBusMessage* msg) {
    DBusMessage* reply = dbus_message_new_method_return(msg);
    dbus_connection_send(conn, reply, NULL);
    dbus_message_unref(reply);
}

/* Walk a{sv} and print/remember the interesting values. */
static void scan_props(DBusMessageIter* dict, const char* path, bool is_char) {
    char uuid[64] = "";
    char flags[160] = "";
    while(dbus_message_iter_get_arg_type(dict) == DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter entry, var;
        const char* key;
        dbus_message_iter_recurse(dict, &entry);
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &var);
        int t = dbus_message_iter_get_arg_type(&var);
        if(t == DBUS_TYPE_STRING) {
            const char* v;
            dbus_message_iter_get_basic(&var, &v);
            if(!strcmp(key, "UUID")) snprintf(uuid, sizeof(uuid), "%s", v);
            printf("    %s = %s\n", key, v);
        } else if(t == DBUS_TYPE_ARRAY &&
                  dbus_message_iter_get_element_type(&var) == DBUS_TYPE_STRING) {
            DBusMessageIter arr;
            dbus_message_iter_recurse(&var, &arr);
            printf("    %s = [", key);
            while(dbus_message_iter_get_arg_type(&arr) == DBUS_TYPE_STRING) {
                const char* v;
                dbus_message_iter_get_basic(&arr, &v);
                printf(" %s", v);
                if(!strcmp(key, "Flags")) {
                    strncat(flags, v, sizeof(flags) - strlen(flags) - 2);
                    strcat(flags, ",");
                }
                dbus_message_iter_next(&arr);
            }
            printf(" ]\n");
        } else if(t == DBUS_TYPE_BOOLEAN) {
            dbus_bool_t v;
            dbus_message_iter_get_basic(&var, &v);
            printf("    %s = %s\n", key, v ? "true" : "false");
        } else {
            printf("    %s = (type %c)\n", key, t);
        }
        dbus_message_iter_next(dict);
    }
    if(is_char && !strcmp(uuid, TX_UUID)) snprintf(tx_path, sizeof(tx_path), "%s", path);
    if(is_char && !strcmp(uuid, RX_UUID)) snprintf(rx_path, sizeof(rx_path), "%s", path);
    if(is_char && !strcmp(uuid, REPORT_UUID) && report_count < 8 && strstr(flags, "notify"))
        snprintf(report_paths[report_count++], sizeof(report_paths[0]), "%s", path);
}

static void on_managed_objects(DBusPendingCall* pending, void* data) {
    DBusMessage* original = data;
    DBusMessage* reply = dbus_pending_call_steal_reply(pending);
    if(dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_ERROR) {
        printf("mock: GetManagedObjects failed: %s\n", dbus_message_get_error_name(reply));
        DBusMessage* err = dbus_message_new_error(original, "org.bluez.Error.Failed", "objects");
        dbus_connection_send(conn, err, NULL);
        dbus_message_unref(err);
    } else {
        DBusMessageIter iter, objs;
        tx_path[0] = rx_path[0] = '\0';
        report_count = 0;
        registrations++;
        dbus_message_iter_init(reply, &iter);
        dbus_message_iter_recurse(&iter, &objs);
        while(dbus_message_iter_get_arg_type(&objs) == DBUS_TYPE_DICT_ENTRY) {
            DBusMessageIter obj, ifaces;
            const char* path;
            dbus_message_iter_recurse(&objs, &obj);
            dbus_message_iter_get_basic(&obj, &path);
            dbus_message_iter_next(&obj);
            dbus_message_iter_recurse(&obj, &ifaces);
            while(dbus_message_iter_get_arg_type(&ifaces) == DBUS_TYPE_DICT_ENTRY) {
                DBusMessageIter ie, props;
                const char* iface;
                dbus_message_iter_recurse(&ifaces, &ie);
                dbus_message_iter_get_basic(&ie, &iface);
                dbus_message_iter_next(&ie);
                dbus_message_iter_recurse(&ie, &props);
                printf("  %s %s\n", path, iface);
                scan_props(&props, path, strcmp(iface, "org.bluez.GattCharacteristic1") == 0);
                dbus_message_iter_next(&ifaces);
            }
            dbus_message_iter_next(&objs);
        }
        reply_empty(original);
        app_ok = true;
        printf("mock: application #%d registered (tx=%s rx=%s, %d HID input reports)\n",
               registrations, tx_path, rx_path, report_count);
    }
    dbus_message_unref(reply);
    dbus_message_unref(original);
}

static void on_adv_props(DBusPendingCall* pending, void* data) {
    DBusMessage* original = data;
    DBusMessage* reply = dbus_pending_call_steal_reply(pending);
    if(dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_ERROR) {
        printf("mock: advertisement GetAll failed: %s\n", dbus_message_get_error_name(reply));
        DBusMessage* err = dbus_message_new_error(original, "org.bluez.Error.Failed", "adv");
        dbus_connection_send(conn, err, NULL);
        dbus_message_unref(err);
    } else {
        DBusMessageIter iter, dict;
        dbus_message_iter_init(reply, &iter);
        dbus_message_iter_recurse(&iter, &dict);
        printf("mock: advertisement\n");
        scan_props(&dict, "", false);
        reply_empty(original);
        adv_ok = true;
    }
    dbus_message_unref(reply);
    dbus_message_unref(original);
}

static void call_back(DBusMessage* original, const char* path, const char* iface,
                      const char* method, const char* arg, DBusPendingCallNotifyFunction fn) {
    DBusMessage* call = dbus_message_new_method_call(
        dbus_message_get_sender(original), path, iface, method);
    if(arg) dbus_message_append_args(call, DBUS_TYPE_STRING, &arg, DBUS_TYPE_INVALID);
    DBusPendingCall* pending;
    dbus_connection_send_with_reply(conn, call, &pending, 3000);
    dbus_pending_call_set_notify(pending, fn, dbus_message_ref(original), NULL);
    dbus_pending_call_unref(pending);
    dbus_message_unref(call);
}

static DBusHandlerResult handler(DBusConnection* c, DBusMessage* msg, void* data) {
    (void)c;
    (void)data;
    if(dbus_message_get_type(msg) == DBUS_MESSAGE_TYPE_SIGNAL) {
        if(dbus_message_is_signal(msg, "org.freedesktop.DBus.Properties", "PropertiesChanged")) {
            for(int i = 0; i < report_count; i++) {
                if(!strcmp(dbus_message_get_path(msg), report_paths[i])) {
                    printf("mock: HID report on %s\n", report_paths[i]);
                    report_values++;
                }
            }
        }
        if(dbus_message_is_signal(msg, "org.freedesktop.DBus.Properties", "PropertiesChanged") &&
           tx_path[0] && strcmp(dbus_message_get_path(msg), tx_path) == 0) {
            DBusMessageIter iter, dict;
            dbus_message_iter_init(msg, &iter);
            dbus_message_iter_next(&iter);
            dbus_message_iter_recurse(&iter, &dict);
            while(dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY) {
                DBusMessageIter entry, var, arr;
                const char* key;
                dbus_message_iter_recurse(&dict, &entry);
                dbus_message_iter_get_basic(&entry, &key);
                dbus_message_iter_next(&entry);
                dbus_message_iter_recurse(&entry, &var);
                if(!strcmp(key, "Value")) {
                    const uint8_t* bytes;
                    int n;
                    dbus_message_iter_recurse(&var, &arr);
                    dbus_message_iter_get_fixed_array(&arr, &bytes, &n);
                    printf("mock: TX value (%d):", n);
                    for(int i = 0; i < n; i++) printf(" %02x", bytes[i]);
                    printf("\n");
                    /* PB_Main{command_id=1, system_ping_response{data="hi"}} */
                    static const uint8_t pong[] = {0x08, 0x08, 0x01, 0x32, 0x04, 0x0a, 0x02, 'h', 'i'};
                    if(n >= (int)sizeof(pong) && memcmp(bytes, pong, sizeof(pong)) == 0) got_pong = true;
                    DBusMessage* confirm = dbus_message_new_method_call(
                        app_owner, tx_path, "org.bluez.GattCharacteristic1", "Confirm");
                    dbus_message_set_no_reply(confirm, true);
                    dbus_connection_send(conn, confirm, NULL);
                    dbus_message_unref(confirm);
                }
                dbus_message_iter_next(&dict);
            }
        }
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    if(dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL)
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char* iface = dbus_message_get_interface(msg);
    const char* member = dbus_message_get_member(msg);
    printf("mock: %s.%s on %s\n", iface, member, dbus_message_get_path(msg));
    if(!strcmp(member, "RegisterApplication")) {
        const char* path;
        dbus_message_get_args(msg, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        snprintf(app_owner, sizeof(app_owner), "%s", dbus_message_get_sender(msg));
        call_back(msg, path, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", NULL,
                  on_managed_objects);
    } else if(!strcmp(member, "RegisterAdvertisement")) {
        const char* path;
        dbus_message_get_args(msg, NULL, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        call_back(msg, path, "org.freedesktop.DBus.Properties", "GetAll",
                  "org.bluez.LEAdvertisement1", on_adv_props);
    } else {
        /* Properties.Set, agent registration, Unregister*, Disconnect */
        reply_empty(msg);
    }
    return DBUS_HANDLER_RESULT_HANDLED;
}

static void emit_connected(bool connected) {
    DBusMessage* sig = dbus_message_new_signal(DEVICE, "org.freedesktop.DBus.Properties",
                                               "PropertiesChanged");
    DBusMessageIter iter, dict, entry, var, inval;
    const char* iface = "org.bluez.Device1";
    const char* key = "Connected";
    dbus_bool_t v = connected;
    dbus_message_iter_init_append(sig, &iter);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &iface);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &dict);
    dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "b", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &v);
    dbus_message_iter_close_container(&entry, &var);
    dbus_message_iter_close_container(&dict, &entry);
    dbus_message_iter_close_container(&iter, &dict);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "s", &inval);
    dbus_message_iter_close_container(&iter, &inval);
    dbus_connection_send(conn, sig, NULL);
    dbus_message_unref(sig);
    printf("mock: device %s\n", connected ? "connected" : "disconnected");
}

static void phone_call(const char* path, const char* method, const uint8_t* value, int len) {
    DBusMessage* call =
        dbus_message_new_method_call(app_owner, path, "org.bluez.GattCharacteristic1", method);
    DBusMessageIter iter, arr, dict;
    dbus_message_iter_init_append(call, &iter);
    if(value) {
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "y", &arr);
        dbus_message_iter_append_fixed_array(&arr, DBUS_TYPE_BYTE, &value, len);
        dbus_message_iter_close_container(&iter, &arr);
        dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY, "{sv}", &dict);
        dbus_message_iter_close_container(&iter, &dict);
    }
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn, call, 3000, &err);
    printf("mock: %s %s -> %s\n", method, path, reply ? "ok" : err.message);
    if(reply) dbus_message_unref(reply);
    dbus_error_free(&err);
    dbus_message_unref(call);
}

int main(int argc, char** argv) {
    int timeout_s = argc > 1 ? atoi(argv[1]) : 30;
    DBusError err;
    dbus_error_init(&err);
    conn = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if(!conn) {
        fprintf(stderr, "mock: no bus: %s\n", err.message);
        return 2;
    }
    if(dbus_bus_request_name(conn, "org.bluez", DBUS_NAME_FLAG_DO_NOT_QUEUE, &err) !=
       DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
        fprintf(stderr, "mock: can't own org.bluez\n");
        return 2;
    }
    dbus_bus_add_match(conn, "type='signal',interface='org.freedesktop.DBus.Properties'", NULL);
    dbus_connection_add_filter(conn, handler, NULL, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("mock: ready\n");

    int step = 0;
    int64_t deadline = now_ms() + timeout_s * 1000;
    while(now_ms() < deadline) {
        dbus_connection_read_write_dispatch(conn, 20);
        if(!app_ok || !adv_ok) continue;
        if(!t_ready) t_ready = now_ms();
        int64_t t = now_ms() - t_ready;
        if(step == 0 && t > 300) {
            emit_connected(true);
            step++;
        } else if(step == 1 && t > 800) {
            phone_call(tx_path, "StartNotify", NULL, 0);
            step++;
        } else if(step == 2 && t > 1200) {
            /* varint length 8 + PB_Main{command_id=1, system_ping_request{data="hi"}} */
            static const uint8_t ping[] = {0x08, 0x08, 0x01, 0x2a, 0x04, 0x0a, 0x02, 'h', 'i'};
            phone_call(rx_path, "WriteValue", ping, sizeof(ping));
            step++;
        } else if(step == 3 && (got_pong || t > 5000)) {
            emit_connected(false);
            step++;
        } else if(step == 4 && registrations >= 2 && report_count > 0) {
            /* phase 2: the HID profile replaced the serial one (Remote app) */
            t_ready = now_ms();
            step++;
        } else if(step == 5 && t > 300) {
            emit_connected(true);
            step++;
        } else if(step == 6 && t > 800) {
            for(int i = 0; i < report_count; i++) phone_call(report_paths[i], "StartNotify", NULL, 0);
            step++;
        } else if(step == 7 && report_values >= 2) {
            emit_connected(false);
            step++;
        }
    }
    printf("mock: HID %s (%d reports)\n", report_values >= 2 ? "PASS" : "FAIL", report_values);
    printf("mock: %s\n", got_pong ? "PASS ping response received" : "FAIL no ping response");
    return got_pong && (!getenv("MOCK_EXPECT_HID") || report_values >= 2) ? 0 : 1;
}
