/**
 * ECE 5730 Final Project: tennis console (Pico 2 W).
 * Based on Hunter Adams' VGA animation demo (vha3@cornell.edu) and his
 * Bluetooth GATT client demo.
 *
 * A Bluetooth LE central: connects to both remotes (GATT servers advertising
 * as "PicoTennis P1"/"P2") and receives their swing, button, pose and status
 * packets as notifications. Runs the game (firmware/game/, a C port of the
 * former web app's simulation), draws it in perspective on VGA, plays sound
 * effects through the DAC, and buzzes a remote's motor when its player hits
 * the ball. A player whose remote isn't connected is played by the
 * auto-player.
 *
 * HARDWARE CONNECTIONS
 *  - GPIO 16 ---> VGA Hsync
 *  - GPIO 17 ---> VGA Vsync
 *  - GPIO 18 ---> VGA Green lo-bit --> 470 ohm resistor --> VGA_Green
 *  - GPIO 19 ---> VGA Green hi_bit --> 330 ohm resistor --> VGA_Green
 *  - GPIO 20 ---> 330 ohm resistor ---> VGA-Blue
 *  - GPIO 21 ---> 330 ohm resistor ---> VGA-Red
 *  - GND ---> VGA-GND
 *  - DAC (MCP4822) on SPI0: GPIO 5 CS, 6 SCK, 7 SDI; see sound.c
 *  - GPIO 2  ---> sound ISR timing, GPIO 3 ---> frame timing (oscilloscope)
 *  - GPIO 0/1 --> UART0 TX/RX, 115200 baud, debug printout (also on USB)
 *
 * RESOURCES USED
 *  - PIO0 state machines 0, 1 and 2 (VGA). initVGA() must run before
 *    cyw43_arch_init(), because the radio driver takes the first free PIO
 *    state machine and the VGA driver claims SMs 0-2 by number.
 *  - DMA channels: 4 for VGA (by claim), plus the radio driver's
 *  - Timer alarm 0 and SPI0 (sound.c); the SDK's alarm pool uses alarm 3
 *  - 2 x 153.6 kBytes of RAM (double-buffered VGA)
 *  - Core 0: Bluetooth (BTstack in the CYW43 background IRQ), network
 *    threads, sound ISR
 *  - Core 1: the game and the drawing, once per VGA frame
 */

/*
AI-GENERATED CODE LABELLING

Regions between the BEGIN/END AI-GENERATED CODE banners were written by
Claude Code (Anthropic, Claude Opus 5.5): first on 2026-10-31 for the
original Pico 2 W console, then on 2026-11-19 when the console moved back
from the web page to the Pico 2 W (the game in firmware/game/, drawing in
render.c), and later that day the link diagnostics (the timestamped log)
and the racket tracking (racket_track.c: the racket follows the remote);
on 2026-12-03 the heartbeat log and LED; and on 2026-12-04 the move from a
WiFi access point (UDP) to a Bluetooth LE central, following Hunter Adams'
GATT client demo, with connection and packet logs; on 2026-12-08 the racket
stream (every pose to core 1, timed on the game's clock, judging returns).

Code OUTSIDE the banners is Hunter Adams' VGA animation demo (frame sync,
core 1 launch, includes). VGA/ is copied unchanged from
VGA_Graphics/Animation_Demo.
*/

// Include the VGA grahics library
#include "VGA/vga16_graphics_v3.h"
// Include standard libraries
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <stdarg.h>
// Include Pico libraries
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/flash.h"
#include "pico/cyw43_arch.h"
#include "pico/util/queue.h"
// Include hardware libraries
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"
#include "hardware/structs/powman.h"
// Include protothreads
#include "pt_cornell_rp2040_v1_4.h"

// ################## BEGIN AI-GENERATED CODE ##################
// Bluetooth LE (BTstack, through the CYW43 driver)
#include "btstack.h"
#include "tennis_ble.h"
#include "tennis_net.h"
#include "sim.h"
#include "render.h"
#include "racket_track.h"
#include "racket_stream.h"
#include "racket_mount.h"
#include "pico/sync.h"
#include "pico/stdio_usb.h"
#include "pico/stdio/driver.h"
#include "sound.h"

#define FRAME_GPIO      3       // high while core 1 steps the game and draws a frame
#define HAPTIC_HIT_MS   60      // buzz the hitter's remote this long on contact
#define HAPTIC_ALIGN_MS 400     // ...and this long when a 5 s hold aligned its racket
#define NOTICE_MS       3000    // an alignment's result stays on the HUD this long
#define MAX_CATCHUP_STEPS 4     // after a stall, don't run more than this many game steps per frame

// Give up on a connection attempt after this long and scan again
#define CONNECT_TIMEOUT_MS 3000

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// Timestamped event line: [ms since boot] ...
#define LOG(fmt, ...) printf("[%7lu] " fmt "\n", (unsigned long)now_ms(), ##__VA_ARGS__)

// TEMPORARY, for debugging the Bluetooth link: a line per packet received
// (USB only, see usb_log). Poses come 100 a second per remote, so only every
// POSE_LOG_EVERY-th is printed (1 = all). Set LOG_PACKETS to 0 to quiet it.
#define LOG_PACKETS     1
#define POSE_LOG_EVERY  10

// A line to the USB serial port only. printf also goes to the UART, whose
// 115200 baud holds core 0 up for about 4 ms a line: at a line per packet
// that would itself delay packet handling.
static void usb_log(const char *fmt, ...)
{
    if (!stdio_usb_connected()) return;
    char buf[192];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    if (n > 0) stdio_usb.out_chars(buf, n);
}

// TENNIS_RESET_* bits as words
static const char *reset_text(uint16_t r)
{
    static char buf[80];
    snprintf(buf, sizeof(buf), "%s%s%s%s%s%s", r & TENNIS_RESET_POWER ? " power-on/brownout" : "",
             r & TENNIS_RESET_BROWNOUT ? " BROWNOUT" : "", r & TENNIS_RESET_RUN ? " reset-pin" : "",
             r & TENNIS_RESET_DEBUG ? " debugger" : "", r & TENNIS_RESET_WATCHDOG ? " watchdog" : "",
             r ? "" : " unknown");
    return buf;
}

// ==================================================
// === remotes (core 0 writes, core 1 reads)
// ==================================================
// Each remote's Bluetooth link. Only LINK_UP counts as connected: the
// console has subscribed to its packets.
typedef enum { LINK_SEARCHING, LINK_CONNECTING, LINK_SUBSCRIBING, LINK_UP } link_state_t;
static const char *const link_state_name[] = { "searching", "connecting", "subscribing", "connected" };

typedef struct {
    volatile link_state_t state;
    hci_con_handle_t con;
    bd_addr_t        addr;
    bd_addr_type_t   addr_type;
    uint16_t         interval;      // connection interval, 1.25 ms units
    volatile int8_t  rssi;          // dBm, read once a second (0 = not yet)
    uint32_t         up_since_ms;
    // A haptic packet BTstack couldn't take at once, sent when it can
    bool             haptic_waiting;
    tennis_pkt_t     haptic;
    btstack_context_callback_registration_t haptic_request;
} remote_link_t;
static remote_link_t links[2];

static volatile int remote_last_swing_dps[2] = { 0, 0 };
static volatile int remote_last_swing_mg[2] = { 0, 0 };

static bool remote_connected(int p)
{
    return links[p].state == LINK_UP;
}

// Swings and button presses, core 0 -> core 1
typedef struct {
    uint8_t type;      // PKT_SWING, PKT_BUTTON or PKT_ALIGN
    uint8_t player;    // 0 or 1
    int16_t peak_dps;
    int16_t aim_dps;
    uint64_t peak_us;  // SWING: when the swing peaked, on this clock (arrival - SWING_AGE_MS)
} input_event_t;
static queue_t input_queue;

// Haptic requests, core 1 -> core 0 (BTstack stays on core 0)
typedef struct { uint8_t player; uint16_t ms; } haptic_req_t;
static queue_t haptic_queue;
// Alignment results, core 1 -> core 0 for the log: player, align_result_t
typedef struct { uint8_t player, result; } align_log_t;
static queue_t align_queue;
// How the game judged each swing (core 1 -> core 0, which logs it: a printf
// on core 1 holds the frame up for the UART and can make it miss the screen).
// From the racket stream: the racket's turn rate and face at the hit.
typedef struct {
    uint8_t player, result;
    bool    from_racket;
    int16_t timing_ms, dps, face_deg;   // face_deg: FACE_UNKNOWN if there was none
} judged_t;
#define FACE_UNKNOWN (-32768)
static queue_t judged_queue;

// Every PKT_POSE, core 0 -> core 1: the game judges returns from the racket
// stream, so none may be skipped (100 a second per remote, ~4 per frame)
typedef struct {
    float    q[4];
    float    max_gyro_dps;
    uint32_t remote_ms;      // the remote's clock at the IMU sample
    uint64_t rx_us;          // when it arrived, this clock
    uint16_t flags;
    uint8_t  player;         // 0 or 1
} pose_event_t;
static queue_t pose_queue;
static volatile uint32_t pose_dropped = 0;   // pose_queue was full

// Racket tracking (core 1), and a summary of it for the status line
static racket_track_t trackers[2];
static volatile int track_pct[2] = { 0, 0 }, track_heading[2] = { 0, 0 };

// ==================================================
// === Bluetooth LE central (core 0)
// ==================================================
// BTstack runs in the CYW43 driver's background interrupt on core 0. Its
// callbacks copy packets into rx_ring and get out; protothread_net handles
// them. The protothreads take BTstack's lock (ble_lock) to call into it.
typedef struct {
    tennis_pkt_t pkt;
    uint8_t  player;    // 0 or 1, from the connection it came on
    uint64_t rx_us;     // when it arrived
} rx_entry_t;

// Up to ~101 packets/s per remote (100 poses, 1 status)
#define RX_RING_SIZE 32
static rx_entry_t rx_ring[RX_RING_SIZE];
static volatile uint32_t rx_head = 0, rx_tail = 0;
static uint32_t rx_dropped = 0;       // ring full
static uint32_t rx_high_water = 0;    // most entries waiting in the ring at once
// Per remote: packets, and gaps in seq (packets the remote numbered but
// never arrived: shouldn't happen over BLE), both since boot
static uint32_t rx_packets[2] = { 0, 0 }, rx_gaps[2] = { 0, 0 };
static int last_seq[2] = { -1, -1 };

static btstack_packet_callback_registration_t hci_callback;
static gatt_client_notification_t notification_listener;
static btstack_timer_source_t connect_timer;
static int connecting_p = -1;     // the player a gap_connect() is under way for
static bool scanning = false;

static void ble_lock(void) { async_context_acquire_lock_blocking(cyw43_arch_async_context()); }
static void ble_unlock(void) { async_context_release_lock(cyw43_arch_async_context()); }

static int player_for_handle(hci_con_handle_t con)
{
    for (int p = 0; p < 2; p++)
        if (links[p].state != LINK_SEARCHING && links[p].state != LINK_CONNECTING && links[p].con == con) return p;
    return -1;
}

static const char *disconnect_reason(uint8_t reason)
{
    switch (reason) {
    case ERROR_CODE_CONNECTION_TIMEOUT: return "supervision timeout: lost the remote";
    case ERROR_CODE_REMOTE_USER_TERMINATED_CONNECTION: return "the remote hung up";
    case ERROR_CODE_CONNECTION_TERMINATED_BY_LOCAL_HOST: return "the console hung up";
    case ERROR_CODE_CONNECTION_FAILED_TO_BE_ESTABLISHED: return "never established";
    default: return "other";
    }
}

// Scan while a remote is missing and no connection attempt is under way;
// stop scanning once both are found
static void ble_next(void)
{
    bool missing = links[0].state == LINK_SEARCHING || links[1].state == LINK_SEARCHING;
    if (connecting_p < 0 && missing && !scanning) {
        gap_start_scan();
        scanning = true;
        LOG("BLE: scanning for %s%s%s", links[0].state == LINK_SEARCHING ? TENNIS_BLE_NAME_P1 : "",
            links[0].state == LINK_SEARCHING && links[1].state == LINK_SEARCHING ? " and " : "",
            links[1].state == LINK_SEARCHING ? TENNIS_BLE_NAME_P2 : "");
    } else if ((!missing || connecting_p >= 0) && scanning) {
        gap_stop_scan();
        scanning = false;
    }
}

// The remote's name in an advertisement: 0 for P1, 1 for P2, -1 for anything else
static int advertised_player(const uint8_t *adv, uint8_t len)
{
    ad_context_t ctx;
    for (ad_iterator_init(&ctx, len, adv); ad_iterator_has_more(&ctx); ad_iterator_next(&ctx)) {
        uint8_t type = ad_iterator_get_data_type(&ctx);
        if (type != BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME && type != BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME)
            continue;
        uint8_t n = ad_iterator_get_data_len(&ctx);
        const uint8_t *name = ad_iterator_get_data(&ctx);
        if (n == strlen(TENNIS_BLE_NAME_P1) && memcmp(name, TENNIS_BLE_NAME_P1, n) == 0) return 0;
        if (n == strlen(TENNIS_BLE_NAME_P2) && memcmp(name, TENNIS_BLE_NAME_P2, n) == 0) return 1;
    }
    return -1;
}

static void connect_timeout(btstack_timer_source_t *ts)
{
    (void)ts;
    if (connecting_p < 0) return;
    LOG("BLE: P%d didn't answer the connection request in %d ms; scanning again", connecting_p + 1,
        CONNECT_TIMEOUT_MS);
    gap_connect_cancel();
    links[connecting_p].state = LINK_SEARCHING;
    connecting_p = -1;
    ble_next();
}

// The answer to turning a remote's notifications on
static void subscribe_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel; (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != GATT_EVENT_QUERY_COMPLETE) return;
    int p = player_for_handle(gatt_event_query_complete_get_handle(packet));
    if (p < 0) return;
    uint8_t status = gatt_event_query_complete_get_att_status(packet);
    if (status != ATT_ERROR_SUCCESS) {
        LOG("BLE: P%d refused the subscription (ATT error 0x%02x); disconnecting", p + 1, status);
        gap_disconnect(links[p].con);
        return;
    }
    links[p].state = LINK_UP;
    links[p].up_since_ms = now_ms();
    LOG("BLE: P%d subscribed: its packets are coming in (P%d -> remote)", p + 1, p + 1);
}

// A notification from either remote: copy it into the ring and get out
static void notification_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel; (void)size;
    if (packet_type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != GATT_EVENT_NOTIFICATION) return;
    int p = player_for_handle(gatt_event_notification_get_handle(packet));
    if (p < 0 || gatt_event_notification_get_value_handle(packet) != TENNIS_TX_VALUE_HANDLE) return;
    if (gatt_event_notification_get_value_length(packet) != sizeof(tennis_pkt_t)) return;
    uint32_t next = (rx_head + 1) % RX_RING_SIZE;
    if (next == rx_tail) {
        rx_dropped++;
        return;
    }
    rx_entry_t *e = &rx_ring[rx_head];
    memcpy(&e->pkt, gatt_event_notification_get_value(packet), sizeof(tennis_pkt_t));
    e->player = (uint8_t)p;
    e->rx_us = time_us_64();
    if (e->pkt.magic != TENNIS_MAGIC) return;
    rx_head = next;
    uint32_t waiting = (rx_head + RX_RING_SIZE - rx_tail) % RX_RING_SIZE;
    if (waiting > rx_high_water) rx_high_water = waiting;
}

// HCI and GAP events: power on, advertisements, connections, disconnections
static void ble_packet_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel; (void)size;
    if (packet_type != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
            bd_addr_t addr;
            gap_local_bd_addr(addr);
            LOG("BLE: on (%s)", bd_addr_to_str(addr));
            ble_next();
        }
        break;

    case GAP_EVENT_ADVERTISING_REPORT: {
        if (connecting_p >= 0) break;
        int p = advertised_player(gap_event_advertising_report_get_data(packet),
                                  gap_event_advertising_report_get_data_length(packet));
        if (p < 0 || links[p].state != LINK_SEARCHING) break;
        remote_link_t *L = &links[p];
        gap_event_advertising_report_get_address(packet, L->addr);
        L->addr_type = (bd_addr_type_t)gap_event_advertising_report_get_address_type(packet);
        LOG("BLE: found P%d at %s (%d dBm); connecting", p + 1, bd_addr_to_str(L->addr),
            (int8_t)gap_event_advertising_report_get_rssi(packet));
        L->state = LINK_CONNECTING;
        connecting_p = p;
        ble_next();   // stops the scan while connecting
        uint8_t err = gap_connect(L->addr, L->addr_type);
        if (err != ERROR_CODE_SUCCESS) {
            LOG("BLE: gap_connect to P%d failed (0x%02x)", p + 1, err);
            L->state = LINK_SEARCHING;
            connecting_p = -1;
            ble_next();
            break;
        }
        btstack_run_loop_set_timer_handler(&connect_timer, connect_timeout);
        btstack_run_loop_set_timer(&connect_timer, CONNECT_TIMEOUT_MS);
        btstack_run_loop_add_timer(&connect_timer);
        break;
    }

    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) == GAP_SUBEVENT_LE_CONNECTION_COMPLETE) {
            int p = connecting_p;
            if (p < 0) {
                // An attempt that timed out, but connected anyway: hang up,
                // and it advertises again
                if (gap_subevent_le_connection_complete_get_status(packet) == ERROR_CODE_SUCCESS)
                    gap_disconnect(gap_subevent_le_connection_complete_get_connection_handle(packet));
                break;
            }
            btstack_run_loop_remove_timer(&connect_timer);
            connecting_p = -1;
            remote_link_t *L = &links[p];
            uint8_t status = gap_subevent_le_connection_complete_get_status(packet);
            if (status != ERROR_CODE_SUCCESS) {
                LOG("BLE: connecting to P%d failed, status 0x%02x; scanning again", p + 1, status);
                L->state = LINK_SEARCHING;
                ble_next();
                break;
            }
            L->con = gap_subevent_le_connection_complete_get_connection_handle(packet);
            L->interval = gap_subevent_le_connection_complete_get_conn_interval(packet);
            L->rssi = 0;
            L->haptic_waiting = false;
            L->state = LINK_SUBSCRIBING;
            last_seq[p] = -1;   // a remote that rebooted starts its seq over
            LOG("BLE: P%d CONNECTED (handle 0x%04x): interval %u.%02u ms, latency %u, timeout %u ms",
                p + 1, L->con, L->interval * 125 / 100, 25 * (L->interval & 3),
                gap_subevent_le_connection_complete_get_conn_latency(packet),
                gap_subevent_le_connection_complete_get_supervision_timeout(packet) * 10);
            // Turn its notifications on. The handles come from the same
            // tennis.gatt the remote is built from, so no discovery.
            static const uint8_t notify_on[2] = { GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION, 0 };
            uint8_t err = gatt_client_write_value_of_characteristic(subscribe_handler, L->con, TENNIS_TX_CCCD_HANDLE,
                                                                    sizeof(notify_on), (uint8_t *)notify_on);
            if (err != ERROR_CODE_SUCCESS) {
                LOG("BLE: couldn't ask P%d for notifications (0x%02x); disconnecting", p + 1, err);
                gap_disconnect(L->con);
            }
            ble_next();   // look for the other remote
        }
        break;

    case HCI_EVENT_LE_META:
        if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_UPDATE_COMPLETE) {
            int p = player_for_handle(hci_subevent_le_connection_update_complete_get_connection_handle(packet));
            if (p < 0) break;
            links[p].interval = hci_subevent_le_connection_update_complete_get_conn_interval(packet);
            LOG("BLE: P%d connection updated: interval %u.%02u ms, latency %u, timeout %u ms", p + 1,
                links[p].interval * 125 / 100, 25 * (links[p].interval & 3),
                hci_subevent_le_connection_update_complete_get_conn_latency(packet),
                hci_subevent_le_connection_update_complete_get_supervision_timeout(packet) * 10);
        }
        break;

    case HCI_EVENT_DISCONNECTION_COMPLETE: {
        int p = player_for_handle(hci_event_disconnection_complete_get_connection_handle(packet));
        if (p < 0) break;
        uint8_t reason = hci_event_disconnection_complete_get_reason(packet);
        LOG("BLE: P%d DISCONNECTED after %lu ms, reason 0x%02x (%s); P%d -> auto", p + 1,
            links[p].state == LINK_UP ? (unsigned long)(now_ms() - links[p].up_since_ms) : 0ul,
            reason, disconnect_reason(reason), p + 1);
        links[p].state = LINK_SEARCHING;
        links[p].con = HCI_CON_HANDLE_INVALID;
        links[p].haptic_waiting = false;
        ble_next();
        break;
    }

    case GAP_EVENT_RSSI_MEASUREMENT: {
        int p = player_for_handle(gap_event_rssi_measurement_get_con_handle(packet));
        if (p >= 0) links[p].rssi = (int8_t)gap_event_rssi_measurement_get_rssi(packet);
        break;
    }

    default:
        break;
    }
}

// Start BTstack as a central with a GATT client, then scan (ble_next, once it's on)
static void ble_init(void)
{
    for (int p = 0; p < 2; p++) {
        links[p].state = LINK_SEARCHING;
        links[p].con = HCI_CON_HANDLE_INVALID;
    }
    l2cap_init();
    sm_init();
    gatt_client_init();
    hci_callback.callback = &ble_packet_handler;
    hci_add_event_handler(&hci_callback);
    // Every notification from every remote; notification_handler sorts them out
    gatt_client_listen_for_characteristic_value_updates(&notification_listener, notification_handler,
                                                         GATT_CLIENT_ANY_CONNECTION, NULL);
    // Passive scan, continuously (30 ms window every 30 ms)
    gap_set_scan_parameters(0, 0x0030, 0x0030);
    // What the console asks of each connection (tennis_net.h)
    gap_set_connection_parameters(0x0030, 0x0030, TENNIS_CONN_INTERVAL, TENNIS_CONN_INTERVAL,
                                  TENNIS_CONN_LATENCY, TENNIS_CONN_SUPERVISION, 0, 0);
    hci_power_control(HCI_POWER_ON);
}

// Buzz player p's remote (p = 0 or 1). If BTstack can't take it now, it's
// sent as soon as it can.
static void haptic_send_waiting(void *context)
{
    remote_link_t *L = (remote_link_t *)context;
    if (!L->haptic_waiting || L->state != LINK_UP) return;
    L->haptic_waiting = false;
    gatt_client_write_value_of_characteristic_without_response(L->con, TENNIS_RX_VALUE_HANDLE,
                                                                sizeof(L->haptic), (uint8_t *)&L->haptic);
}

static void remote_send_haptic(int p, uint16_t ms)
{
    ble_lock();
    remote_link_t *L = &links[p];
    if (L->state == LINK_UP) {
        L->haptic = (tennis_pkt_t){ .magic = TENNIS_MAGIC, .type = PKT_HAPTIC, .player = p + 1, .duration_ms = ms };
        uint8_t err = gatt_client_write_value_of_characteristic_without_response(L->con, TENNIS_RX_VALUE_HANDLE,
                                                                                 sizeof(L->haptic), (uint8_t *)&L->haptic);
        if (err != ERROR_CODE_SUCCESS && !L->haptic_waiting) {
            L->haptic_waiting = true;
            L->haptic_request.callback = haptic_send_waiting;
            L->haptic_request.context = L;
            gatt_client_request_to_write_without_response(&L->haptic_request, L->con);
        }
    }
    ble_unlock();
}

// ==================================================
// === packets and the LED (core 0)
// ==================================================
// TEMPORARY packet log: one line per packet (every POSE_LOG_EVERY-th pose),
// with the time since the last packet from that remote
static void log_packet(int p, const tennis_pkt_t *pkt, uint64_t rx_us)
{
    static uint64_t last_us[2];
    static uint32_t poses[2];
    long gap_ms = last_us[p] ? (long)((rx_us - last_us[p]) / 1000) : 0;
    last_us[p] = rx_us;
    unsigned long t = (unsigned long)(rx_us / 1000);
    switch (pkt->type) {
    case PKT_POSE: {
        if (++poses[p] % POSE_LOG_EVERY != 0) return;
        float q[4], g;
        uint16_t f;
        pose_unpack(pkt, q, &g, &f);
        usb_log("[%7lu] RX P%d #%3u +%3ld ms POSE (every %d) q %+.3f %+.3f %+.3f %+.3f  max gyro %4.0f dps  flags 0x%02x\r\n",
                t, p + 1, pkt->seq, gap_ms, POSE_LOG_EVERY, q[0], q[1], q[2], q[3], g, f);
        break;
    }
    case PKT_STATUS:
        usb_log("[%7lu] RX P%d #%3u +%3ld ms STATUS up %lu ms, reset:%s, IMU %s 0x%02x, ISR max %d us, "
                "remote dropped %u\r\n", t, p + 1, pkt->seq, gap_ms, (unsigned long)pkt->remote_ms,
                reset_text(STATUS_RESET(pkt)), STATUS_WHO_AM_I(pkt) < 0 ? "DOWN" : "ok",
                STATUS_WHO_AM_I(pkt) & 0xff, STATUS_ISR_US(pkt), STATUS_TX_DROPPED(pkt));
        break;
    case PKT_SWING:
        usb_log("[%7lu] RX P%d #%3u +%3ld ms SWING %d dps (%u mg), gyro X %d, peak %d ms ago\r\n",
                t, p + 1, pkt->seq, gap_ms, pkt->peak_dps, pkt->peak_mg, pkt->aim_dps, SWING_AGE_MS(pkt));
        break;
    case PKT_BUTTON:
        usb_log("[%7lu] RX P%d #%3u +%3ld ms BUTTON\r\n", t, p + 1, pkt->seq, gap_ms);
        break;
    case PKT_ALIGN:
        usb_log("[%7lu] RX P%d #%3u +%3ld ms ALIGN\r\n", t, p + 1, pkt->seq, gap_ms);
        break;
    default:
        usb_log("[%7lu] RX P%d #%3u +%3ld ms type %u?\r\n", t, p + 1, pkt->seq, gap_ms, pkt->type);
        break;
    }
}

// The onboard LED: on while both remotes are connected, blinking while one
// or both are missing
static PT_THREAD (protothread_led(struct pt *pt))
{
    PT_BEGIN(pt);
    static bool on = false;
    while (1) {
        PT_YIELD_usec(250000);
        bool want = (remote_connected(0) && remote_connected(1)) ? true : !on;
        if (want != on) {
            on = want;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
        }
    }
    PT_END(pt);
}

// Remote packets in, haptic requests out
static PT_THREAD (protothread_net(struct pt *pt))
{
    PT_BEGIN(pt);
    while (1) {
        PT_YIELD_UNTIL(pt, rx_tail != rx_head || !queue_is_empty(&haptic_queue) || !queue_is_empty(&judged_queue) ||
                           !queue_is_empty(&align_queue));

        while (rx_tail != rx_head) {
            const rx_entry_t *e = &rx_ring[rx_tail];
            int p = e->player;
            if (e->pkt.player != p + 1) {
                LOG("P%d's connection carried a packet from P%d: is a remote flashed with the wrong image?",
                    p + 1, e->pkt.player);
            }
            // seq counts every packet the remote sent, and BLE delivers them
            // all in order: a gap is a bug, not radio loss
            int delta = last_seq[p] < 0 ? 1 : ((e->pkt.seq - last_seq[p]) & 0xff);
            if (delta != 1) {
                LOG("P%d seq %d -> %u: %d packet%s missing", p + 1, last_seq[p], e->pkt.seq, delta - 1,
                    delta == 2 ? "" : "s");
                if (delta > 1 && delta < 128) rx_gaps[p] += delta - 1;
            }
            last_seq[p] = e->pkt.seq;
            rx_packets[p]++;
            if (LOG_PACKETS) log_packet(p, &e->pkt, e->rx_us);

            if (e->pkt.type == PKT_STATUS) {
                // Its first status after connecting says why it last started
                static bool status_seen[2];
                static int16_t last_who[2];
                if (!status_seen[p]) {
                    LOG("P%d status: up %lu ms, reset cause:%s, IMU %s", p + 1, (unsigned long)e->pkt.remote_ms,
                        reset_text(STATUS_RESET(&e->pkt)), STATUS_WHO_AM_I(&e->pkt) < 0 ? "NOT RESPONDING" : "ok");
                } else if ((STATUS_WHO_AM_I(&e->pkt) < 0) != (last_who[p] < 0)) {
                    LOG("P%d IMU %s", p + 1, STATUS_WHO_AM_I(&e->pkt) < 0 ? "STOPPED RESPONDING" : "is back");
                }
                status_seen[p] = true;
                last_who[p] = STATUS_WHO_AM_I(&e->pkt);
            }
            if (e->pkt.type == PKT_POSE) {
                float q[4], max_gyro;
                uint16_t flags;
                pose_unpack(&e->pkt, q, &max_gyro, &flags);
                pose_event_t pe = { { q[0], q[1], q[2], q[3] }, max_gyro, e->pkt.remote_ms, e->rx_us, flags,
                                    (uint8_t)p };
                if (!queue_try_add(&pose_queue, &pe)) pose_dropped++;
            }
            if (e->pkt.type == PKT_SWING || e->pkt.type == PKT_BUTTON || e->pkt.type == PKT_ALIGN) {
                int16_t age = e->pkt.type == PKT_SWING ? SWING_AGE_MS(&e->pkt) : 0;
                // A real age is under ~250 ms (SWING_MAX_MS plus queueing)
                if (age < 0 || age > 500) age = 0;
                input_event_t in = { e->pkt.type, (uint8_t)p, e->pkt.peak_dps, e->pkt.aim_dps,
                                     e->rx_us - (uint64_t)age * 1000 };
                queue_try_add(&input_queue, &in);
                if (e->pkt.type == PKT_SWING) {
                    remote_last_swing_dps[p] = e->pkt.peak_dps;
                    remote_last_swing_mg[p] = e->pkt.peak_mg;
                    LOG("P%d swing %d dps (%u mg), gyro X %d, peak %d ms before it arrived", p + 1,
                        e->pkt.peak_dps, e->pkt.peak_mg, e->pkt.aim_dps, age);
                } else if (e->pkt.type == PKT_BUTTON) {
                    LOG("P%d serve button", p + 1);
                } else {
                    LOG("P%d serve button held 5 s: align", p + 1);
                }
            }
            rx_tail = (rx_tail + 1) % RX_RING_SIZE;
        }

        haptic_req_t hp;
        while (queue_try_remove(&haptic_queue, &hp)) remote_send_haptic(hp.player, hp.ms);

        align_log_t al;
        while (queue_try_remove(&align_queue, &al)) {
            static const char *why[] = { "aligned: the head's direction is now straight ahead",
                                         "NOT aligned: no live pose from the remote",
                                         "NOT aligned: the racket was moving (hold it still)",
                                         "NOT aligned: the racket wasn't pointed at the screen (within 45 deg of level)" };
            LOG("P%d %s", al.player + 1, al.result < 4 ? why[al.result] : "?");
        }

        // How the game judged each swing: tune HIT_WINDOW_MS and
        // HIT_WINDOW_CENTER_MS (the average of these timings; game_const.h) from these
        judged_t j;
        while (queue_try_remove(&judged_queue, &j)) {
            static const char *word[] = { "no ball coming", "serve", "HIT", "EARLY", "LATE" };
            const char *w = j.result < 5 ? word[j.result] : "?";
            if (j.from_racket) {
                char face[16];
                if (j.face_deg == FACE_UNKNOWN) snprintf(face, sizeof(face), "flat");
                else snprintf(face, sizeof(face), "%+d deg", j.face_deg);
                LOG("P%d racket judged %s: %+d ms from the planned contact (window %+.0f +/-%.0f ms, volley +/-%.0f), "
                    "turning %d deg/s (hit at %.0f, full %.0f), face %s",
                    j.player + 1, w, j.timing_ms, HIT_WINDOW_CENTER_MS, HIT_WINDOW_MS, VOLLEY_HIT_WINDOW_MS, j.dps,
                    HIT_MIN_DPS, RACKET_FAST_DPS, face);
            } else if (j.result == SWING_HIT || j.result == SWING_EARLY || j.result == SWING_LATE)
                LOG("P%d swing judged %s: peak %+d ms from the planned contact (window %+.0f +/-%.0f ms, volley +/-%.0f)",
                    j.player + 1, w, j.timing_ms, HIT_WINDOW_CENTER_MS, HIT_WINDOW_MS, VOLLEY_HIT_WINDOW_MS);
            else
                LOG("P%d swing judged: %s", j.player + 1, w);
        }
    }
    PT_END(pt);
}

// ==================================================
// === status (core 0)
// ==================================================
// Frame statistics from core 1, for the status line
static volatile uint32_t frame_count = 0, frame_us_max = 0, frame_overruns = 0;

// At 10 Hz: stalls of this core. Once a second: each link's signal
// strength, and the status line.
static PT_THREAD (protothread_status(struct pt *pt))
{
    PT_BEGIN(pt);
    static uint32_t last_frames = 0, last_tick_ms = 0;
    static uint32_t last_packets[2] = { 0, 0 };
    static int tick = 0;
    PT_INTERVAL_INIT();
    while (1) {
        PT_YIELD_INTERVAL(100000);
        uint32_t now = now_ms();
        // Core 0 runs the radio: if this thread runs late, so did packet handling
        if (last_tick_ms && now - last_tick_ms > 300) LOG("console core 0 held up %lu ms", (unsigned long)(now - last_tick_ms - 100));
        last_tick_ms = now;

        if (++tick % 10 != 0) continue;

        // Ask each connected remote's link for its RSSI (the answer comes as
        // GAP_EVENT_RSSI_MEASUREMENT, in time for the next line)
        ble_lock();
        for (int p = 0; p < 2; p++)
            if (links[p].state == LINK_UP) gap_read_rssi(links[p].con);
        ble_unlock();

        // Per remote: its link state and interval, packets this second (101
        // expected: 100 poses, 1 status), seq gaps since boot, RSSI. Per
        // racket: how much of it follows the remote (100% = all) and its
        // heading (0 = toward the net).
        char rl[2][64];
        for (int p = 0; p < 2; p++) {
            const remote_link_t *L = &links[p];
            if (L->state == LINK_UP)
                snprintf(rl[p], sizeof(rl[p]), "P%d up %u.%02u ms %lu/s gaps %lu %d dBm", p + 1,
                         L->interval * 125 / 100, 25 * (L->interval & 3),
                         (unsigned long)(rx_packets[p] - last_packets[p]), (unsigned long)rx_gaps[p], L->rssi);
            else
                snprintf(rl[p], sizeof(rl[p]), "P%d %s (auto)", p + 1, link_state_name[L->state]);
            last_packets[p] = rx_packets[p];
        }
        uint32_t frames = frame_count;
        LOG("%s; %s; racket P1 %d%% %+d deg, P2 %d%% %+d deg; "
            "rx ring max %lu dropped %lu, poses dropped %lu; %lu fps, frame max %lu us, overruns %lu",
            rl[0], rl[1], track_pct[0], track_heading[0], track_pct[1], track_heading[1],
            (unsigned long)rx_high_water, (unsigned long)rx_dropped, (unsigned long)pose_dropped,
            (unsigned long)(frames - last_frames), (unsigned long)frame_us_max, (unsigned long)frame_overruns);
        last_frames = frames;
        frame_us_max = 0;
        rx_high_water = 0;
    }
    PT_END(pt);
}

// ==================================================
// === game and drawing (core 1)
// ==================================================
static sim_t sim;   // core 1 only

static float rand01(void) { return (float)rand() / ((float)RAND_MAX + 1.0f); }

// Each player's last swing, for the HUD
static swing_result_t last_result[2];
static int last_timing_ms[2];
static bool swung[2];
// ...when the racket stream judged it: its turn rate and face at the hit
static bool last_from_racket[2];
static int last_racket_dps[2], last_face_deg[2];
// The last alignment's result, on the HUD until notice_until_ms
static char notice[40];
static uint32_t notice_until_ms;

// Each remote's clock against this one, to time its racket samples
static racket_clock_t clocks[2];

static void handle_game_events(void)
{
    game_event_t ev[SIM_MAX_EVENTS];
    int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        switch (ev[i].type) {
        case EV_SWING: {
            int p = ev[i].player;
            last_result[p] = ev[i].result;
            last_timing_ms[p] = (int)lroundf(ev[i].timing_ms);
            swung[p] = true;
            last_from_racket[p] = ev[i].from_racket;
            last_racket_dps[p] = (int)lroundf(ev[i].peak_dps);
            last_face_deg[p] = isnan(ev[i].face_deg) ? FACE_UNKNOWN : (int)lroundf(ev[i].face_deg);
            // Core 0 logs it (no printing on core 1)
            int t = last_timing_ms[p] < -32768 ? -32768 : (last_timing_ms[p] > 32767 ? 32767 : last_timing_ms[p]);
            judged_t j = { (uint8_t)p, (uint8_t)ev[i].result, ev[i].from_racket, (int16_t)t,
                           (int16_t)last_racket_dps[p], (int16_t)last_face_deg[p] };
            queue_try_add(&judged_queue, &j);
            break;
        }
        case EV_HIT:
            sound_play(SFX_HIT);
            // Buzz the hitter's remote on contact
            if (remote_connected(ev[i].player)) {
                haptic_req_t h = { (uint8_t)ev[i].player, HAPTIC_HIT_MS };
                queue_try_add(&haptic_queue, &h);
            }
            break;
        case EV_BOUNCE: if (ev[i].loud) sound_play(SFX_BOUNCE); break;
        case EV_NET:    sound_play(SFX_NET); break;
        case EV_CHEER:  sound_play(SFX_CHEER); break;
        default: break;
        }
    }
}

// Once per VGA frame: apply remote input, step the game by the time that
// passed (fixed DT steps), and draw
static PT_THREAD (protothread_frame(struct pt *pt))
{
    PT_BEGIN(pt);
    static uint64_t last_us, acc_us;
    static const uint64_t step_us = (uint64_t)(DT_MS * 1000.0 + 0.5);
    last_us = time_us_64();
    acc_us = 0;
    while (1) {
        // Wait for the signal that the buffer's changed
        PT_YIELD_UNTIL(pt, draw_start_signal());
        gpio_put(FRAME_GPIO, 1);
        uint64_t start = time_us_64();

        input_event_t in;
        while (queue_try_remove(&input_queue, &in)) {
            if (in.type == PKT_SWING) {
                // The game's clock is at the last frame (last_us): how long
                // before that the swing peaked. Network latency (a few ms) isn't counted.
                float age_ms = last_us > in.peak_us ? (last_us - in.peak_us) / 1000.0f : 0;
                sim_on_swing(&sim, in.player, in.peak_dps, in.aim_dps, age_ms);
            } else if (in.type == PKT_ALIGN) {
                // Held 5 s, head pointed at the screen: that's straight ahead
                align_result_t a = racket_track_align(&trackers[in.player]);
                static const char *say[] = { "racket aligned", "no racket data: not aligned",
                                             "hold still to align", "point the racket at the screen to align" };
                snprintf(notice, sizeof(notice), "P%d: %s", in.player + 1, say[a]);
                notice_until_ms = now_ms() + NOTICE_MS;
                align_log_t al = { in.player, (uint8_t)a };
                queue_try_add(&align_queue, &al);
                if (a == ALIGN_OK) {
                    haptic_req_t h = { in.player, HAPTIC_ALIGN_MS };
                    queue_try_add(&haptic_queue, &h);
                }
            } else {
                sim_on_button(&sim, in.player);
            }
        }

        // Every pose since the last frame: to the racket tracker (drawing),
        // and as a racket sample on the game's clock (hitting). The game is
        // at this clock's last_us - acc_us.
        pose_event_t pe;
        float frame_gyro[2] = { 0, 0 };
        while (queue_try_remove(&pose_queue, &pe)) {
            int p = pe.player;
            racket_track_pose(&trackers[p], (quat_t){ pe.q[0], pe.q[1], pe.q[2], pe.q[3] }, pe.flags,
                              pe.max_gyro_dps, (uint32_t)(pe.rx_us / 1000));
            if (pe.max_gyro_dps > frame_gyro[p]) frame_gyro[p] = pe.max_gyro_dps;
            racket_sample_t rs;
            if (racket_stream_sample(&clocks[p], &trackers[p], pe.flags, pe.max_gyro_dps, pe.remote_ms, pe.rx_us,
                                     sim.time_ms, last_us - acc_us, &rs))
                sim_on_racket(&sim, p, &rs);
        }
        for (int p = 0; p < 2; p++) racket_clock_creep(&clocks[p], start - last_us);

        acc_us += start - last_us;
        float dt_s = (start - last_us) / 1e6f;
        last_us = start;
        if (acc_us > MAX_CATCHUP_STEPS * step_us) acc_us = MAX_CATCHUP_STEPS * step_us;
        while (acc_us >= step_us) {
            sim_step(&sim);
            handle_game_events();
            acc_us -= step_us;
        }

        // Racket tracking (the poses went to the trackers above): each
        // player's racket as their remote holds it, and how much of the drawn
        // racket that is
        racket_override_t rackets[2];
        uint32_t now = now_ms();
        for (int p = 0; p < 2; p++) {
            // How fast the racket's turning: this frame's poses, else the last one's
            rackets[p].speed_dps = frame_gyro[p] > 0 ? frame_gyro[p] : trackers[p].max_gyro_dps;
            qvec_t d, n;
            rackets[p].weight = racket_track_update(&trackers[p], p, now, dt_s, &d, &n);
            rackets[p].dir = (vec3_t){ d.x, d.y, d.z };
            rackets[p].normal = (vec3_t){ n.x, n.y, n.z };
            track_pct[p] = (int)(rackets[p].weight * 100);
            track_heading[p] = (int)racket_track_heading_deg(&trackers[p]);
        }

        hud_status_t hud;
        for (int p = 0; p < 2; p++) {
            hud.connected[p] = remote_connected(p);
            hud.last_swing_dps[p] = remote_last_swing_dps[p];
            hud.last_swing_mg[p] = remote_last_swing_mg[p];
            hud.last_result[p] = last_result[p];
            hud.last_timing_ms[p] = last_timing_ms[p];
            hud.swung[p] = swung[p];
            hud.notice = now_ms() < notice_until_ms ? notice : NULL;
            hud.from_racket[p] = last_from_racket[p];
            hud.racket_dps[p] = last_racket_dps[p];
            hud.face_deg[p] = last_face_deg[p] == FACE_UNKNOWN ? HUD_NO_FACE : last_face_deg[p];
            hud.link[p] = link_state_name[links[p].state];
        }
        render_frame(&sim, &hud, rackets, dt_s);

        uint32_t us = (uint32_t)(time_us_64() - start);
        if (us > frame_us_max) frame_us_max = us;
        // A frame that takes longer than one VGA frame draws into the buffer on screen
        if (us > step_us) frame_overruns++;
        frame_count++;
        gpio_put(FRAME_GPIO, 0);
    }
    PT_END(pt);
}
// ################### END AI-GENERATED CODE ###################

// ========================================
// === core 1 main -- started in main below
// ========================================
void core1_main(){
  // ################## BEGIN AI-GENERATED CODE ##################
  // Let core 0 pause this core while it writes flash: BTstack stores its
  // keys there, and an unpaused core 1 fails an assert that stops core 0
  flash_safe_execute_core_init();
  pt_add_thread(protothread_frame);
  // ################### END AI-GENERATED CODE ###################
  // Start the scheduler
  pt_schedule_start ;
}

// ========================================
// === main
// ========================================
// USE ONLY C-sdk library
int main(){
  set_sys_clock_khz(150000, true) ;
  // initialize stio
  stdio_init_all() ;
  // initialize VGA (before the radio driver claims a PIO state machine)
  initVGA() ;

  // ################## BEGIN AI-GENERATED CODE ##################
  printf("Tennis console (Pico 2 W)\n");
  {
      // Why this board started (BROWNOUT: the supply dipped)
      uint32_t r = powman_hw->chip_reset;
      uint16_t cause = 0;
      if (r & POWMAN_CHIP_RESET_HAD_POR_BITS) cause |= TENNIS_RESET_POWER;
      if (r & POWMAN_CHIP_RESET_HAD_BOR_BITS) cause |= TENNIS_RESET_BROWNOUT;
      if (r & POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS) cause |= TENNIS_RESET_RUN;
      if (r & (POWMAN_CHIP_RESET_HAD_DP_RESET_REQ_BITS | POWMAN_CHIP_RESET_HAD_RESCUE_BITS)) cause |= TENNIS_RESET_DEBUG;
      if (watchdog_caused_reboot()) cause |= TENNIS_RESET_WATCHDOG;
      printf("Reset cause:%s\n", reset_text(cause));
  }
  sound_init();
  gpio_init(FRAME_GPIO);
  gpio_set_dir(FRAME_GPIO, GPIO_OUT);
  gpio_put(FRAME_GPIO, 0);
  queue_init(&input_queue, sizeof(input_event_t), 16);
  queue_init(&haptic_queue, sizeof(haptic_req_t), 8);
  queue_init(&align_queue, sizeof(align_log_t), 4);
  queue_init(&judged_queue, sizeof(judged_t), 8);
  queue_init(&pose_queue, sizeof(pose_event_t), 32);
  racket_track_init(&trackers[0], (quat_t)RACKET_MOUNT_P1);
  racket_track_init(&trackers[1], (quat_t)RACKET_MOUNT_P2);
  srand(time_us_32());
  sim_init(&sim, remote_connected, rand01);
  render_init();
  // ################### END AI-GENERATED CODE ###################

  // ################## BEGIN AI-GENERATED CODE ##################
  // The radio (after initVGA, see above), then Bluetooth: scan for the remotes
  if (cyw43_arch_init()) {
      printf("failed to initialise the radio (CYW43)\n");
      return 1;
  }
  // The LED blinks until both remotes are connected (protothread_led)
  cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
  ble_init();
  printf("Bluetooth LE central: looking for '%s' and '%s'\n", TENNIS_BLE_NAME_P1, TENNIS_BLE_NAME_P2);
  // ################### END AI-GENERATED CODE ###################

  // Bruce Land: with protothreads, give core 0 a moment before starting core 1
  sleep_ms(10);
  // start core 1
  multicore_reset_core1();
  multicore_launch_core1(&core1_main);
  // add threads
  // ################## BEGIN AI-GENERATED CODE ##################
  pt_add_thread(protothread_net);
  pt_add_thread(protothread_status);
  pt_add_thread(protothread_led);
  // ################### END AI-GENERATED CODE ###################
  // start scheduler
  pt_schedule_start ;
}
