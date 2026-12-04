/**
 * ECE 5730 Final Project: tennis console (Pico 2 W).
 * Based on Hunter Adams' VGA animation demo (vha3@cornell.edu), the
 * pico-examples access_point demo (Raspberry Pi) that Bruce Land's
 * access_point_server builds on, and the WiFi/UDP demo.
 *
 * Runs a WiFi access point that both remotes join and receives their swing,
 * button and heartbeat packets over UDP. Runs the game (firmware/game/, a C
 * port of the former web app's simulation), draws it in perspective on VGA, plays
 * sound effects through the DAC, and buzzes a remote's motor when its player
 * hits the ball. A player whose remote is silent for REMOTE_TIMEOUT_MS is
 * played by the auto-player.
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
 *    cyw43_arch_init(), because the WiFi driver takes the first free PIO
 *    state machine and the VGA driver claims SMs 0-2 by number.
 *  - DMA channels: 4 for VGA (by claim), plus the WiFi driver's
 *  - Timer alarm 0 and SPI0 (sound.c); the SDK's alarm pool uses alarm 3
 *  - 2 x 153.6 kBytes of RAM (double-buffered VGA)
 *  - Core 0: WiFi/lwIP (background IRQ), network threads, sound ISR
 *  - Core 1: the game and the drawing, once per VGA frame
 */

/*
AI-GENERATED CODE LABELLING

Regions between the BEGIN/END AI-GENERATED CODE banners were written by
Claude Code (Anthropic, Claude Opus 5.5): first on 2026-10-31 for the
original Pico 2 W console, then on 2026-11-19 when the console moved back
from the web page to the Pico 2 W (the game in firmware/game/, drawing in
render.c), and later that day the link diagnostics (the timestamped log)
and the racket tracking (racket_track.c: the racket follows the remote); and
on 2026-12-03 the heartbeat log and the LED flash per heartbeat received.

Code OUTSIDE the banners is Hunter Adams' VGA animation demo (frame sync,
core 1 launch, includes) and the pico-examples access_point demo (access
point and DHCP server setup), moved into this file. dhcpserver/ is copied
unchanged from pico-examples (tag sdk-2.3.0), and VGA/ is copied unchanged
from VGA_Graphics/Animation_Demo.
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
#include "pico/cyw43_arch.h"
#include "pico/util/queue.h"
// Include hardware libraries
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"
#include "hardware/structs/powman.h"
// LWIP libraries
#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "lwip/ip4_addr.h"
// Access point helpers (pico-examples)
#include "dhcpserver.h"
// Include protothreads
#include "pt_cornell_rp2040_v1_4.h"

// ################## BEGIN AI-GENERATED CODE ##################
#include "tennis_net.h"
#include "sim.h"
#include "render.h"
#include "racket_track.h"
#include "racket_mount.h"
#include "pico/sync.h"
#include "pico/stdio_usb.h"
#include "pico/stdio/driver.h"
#include "sound.h"

#define FRAME_GPIO      3       // high while core 1 steps the game and draws a frame
#define HAPTIC_HIT_MS   60      // buzz the hitter's remote this long on contact
#define MAX_CATCHUP_STEPS 4     // after a stall, don't run more than this many game steps per frame

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// Timestamped event line: [ms since boot] ...
#define LOG(fmt, ...) printf("[%7lu] " fmt "\n", (unsigned long)now_ms(), ##__VA_ARGS__)

// Debugging missed heartbeats: one line per heartbeat received (USB only, see
// hb_log), and the onboard LED flashes LED_PULSE_MS for each one. Set to 0 to
// quiet the log; the LED flashes either way.
#define LOG_HEARTBEATS 1
#define LED_PULSE_MS   30

// A line to the USB serial port only. printf also goes to the UART, whose
// 115200 baud holds core 0 up for about 4 ms a line: at 20 heartbeats a
// second that would itself delay packet handling.
static void hb_log(const char *fmt, ...)
{
    if (!stdio_usb_connected()) return;
    char buf[160];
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
// When each remote was last heard from; 0 = never. A 32-bit store/load can't tear.
static volatile uint32_t remote_last_ms[2] = { 0, 0 };
static volatile int remote_last_swing_dps[2] = { 0, 0 };
static volatile int ap_stations = 0;

static bool remote_connected(int p)
{
    uint32_t t = remote_last_ms[p];
    return t != 0 && (now_ms() - t) < REMOTE_TIMEOUT_MS;
}

// Swings and button presses, core 0 -> core 1
typedef struct {
    uint8_t type;      // PKT_SWING or PKT_BUTTON
    uint8_t player;    // 0 or 1
    int16_t peak_dps;
    int16_t aim_dps;
    uint64_t peak_us;  // SWING: when the swing peaked, on this clock (arrival - SWING_AGE_MS)
} input_event_t;
static queue_t input_queue;

// Haptic requests, core 1 -> core 0 (lwIP stays on core 0): the player, 0 or 1
static queue_t haptic_queue;

// The latest PKT_POSE per player, core 0 -> core 1, behind a spin lock (a
// quaternion is four floats, so a plain copy could tear)
typedef struct {
    bool     fresh;          // not yet taken by core 1
    quat_t   q;
    uint16_t flags;
    float    max_gyro_dps;
    uint32_t rx_ms;
} pose_in_t;
static pose_in_t pose_in[2];
static critical_section_t pose_lock;

// Racket tracking (core 1), and a summary of it for the status line
static racket_track_t trackers[2];
static volatile int track_pct[2] = { 0, 0 }, track_heading[2] = { 0, 0 };

// ==================================================
// === networking (core 0)
// ==================================================
// Packets are copied out of lwIP in the receive callback, with the sender's
// address, and handled by protothread_net. Single producer (the lwIP
// background IRQ) and single consumer (the thread), both on core 0.
typedef struct {
    tennis_pkt_t pkt;
    ip_addr_t addr;
    uint64_t rx_us;     // when it arrived
} rx_entry_t;

// Up to ~110 packets/s per remote (100 poses, 10 heartbeats)
#define RX_RING_SIZE 32
static rx_entry_t rx_ring[RX_RING_SIZE];
static volatile uint32_t rx_head = 0, rx_tail = 0;
static uint32_t rx_dropped = 0;       // ring full
static uint32_t rx_high_water = 0;    // most entries waiting in the ring at once
// Per remote: new packets, and packets lost on the air (gaps in seq), both
// since boot, for the once-a-second status line
static uint32_t rx_packets[2] = { 0, 0 }, rx_lost[2] = { 0, 0 };

static struct udp_pcb *remote_pcb;
static ip_addr_t remote_addr[2];
static bool remote_seen[2] = { false, false };

// Runs in the lwIP background interrupt: copy and get out
static void remote_udp_recv(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                            const ip_addr_t *addr, u16_t port)
{
    if (p == NULL) return;
    uint32_t next = (rx_head + 1) % RX_RING_SIZE;
    if (p->tot_len == sizeof(tennis_pkt_t)) {
        if (next == rx_tail) {
            rx_dropped++;
        } else {
            rx_entry_t *e = &rx_ring[rx_head];
            pbuf_copy_partial(p, &e->pkt, sizeof(tennis_pkt_t), 0);
            ip_addr_copy(e->addr, *addr);
            e->rx_us = time_us_64();
            if (e->pkt.magic == TENNIS_MAGIC && (e->pkt.player == 1 || e->pkt.player == 2)) rx_head = next;
            uint32_t waiting = (rx_head + RX_RING_SIZE - rx_tail) % RX_RING_SIZE;
            if (waiting > rx_high_water) rx_high_water = waiting;
        }
    }
    pbuf_free(p);
}

static void remote_udp_init(void)
{
    cyw43_arch_lwip_begin();
    remote_pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (remote_pcb == NULL || udp_bind(remote_pcb, IP_ANY_TYPE, TENNIS_UDP_PORT) != ERR_OK) {
        printf("UDP setup failed\n");
    } else {
        udp_recv(remote_pcb, remote_udp_recv, NULL);
    }
    cyw43_arch_lwip_end();
}

// Buzz player p's remote (p = 0 or 1)
static void remote_send_haptic(int p, uint16_t ms)
{
    if (!remote_seen[p]) return;   // no address to send to yet
    tennis_pkt_t pkt = { .magic = TENNIS_MAGIC, .type = PKT_HAPTIC, .player = p + 1, .duration_ms = ms };
    cyw43_arch_lwip_begin();
    struct pbuf *pb = pbuf_alloc(PBUF_TRANSPORT, sizeof(pkt), PBUF_RAM);
    if (pb != NULL) {
        memcpy(pb->payload, &pkt, sizeof(pkt));
        udp_sendto(remote_pcb, pb, &remote_addr[p], TENNIS_UDP_PORT);
        pbuf_free(pb);
    }
    cyw43_arch_lwip_end();
}

// What the console knows about each remote's link, for the log
typedef struct {
    int      last_seq;           // -1 before the first packet
    uint32_t last_rx_ms;         // console clock at the last new packet
    uint32_t last_hb_remote_ms;  // the remote's clock in its last heartbeat (0 = none yet)
    int16_t  rssi;               // from its heartbeats (tennis_net.h)
    uint16_t send_fails;
    uint16_t reset_cause;
    bool     had_heartbeat;
} link_info_t;
static link_info_t link_info[2] = { { .last_seq = -1 }, { .last_seq = -1 } };

// Log a silence this long (4 heartbeats): the remote drops to auto at REMOTE_TIMEOUT_MS
#define SILENCE_LOG_MS 400

// The log entries for one new (not duplicate) packet from player p. A silence
// is explained from the packet that ends it:
//  - the remote's clock went back: it rebooted (its reset cause says why);
//  - packets are missing (seq jumped): they were lost on the air;
//  - none missing: the remote didn't send (its core 0 was held up).
static void log_link(int p, const tennis_pkt_t *pkt, int delta, bool *rebooted)
{
    link_info_t *L = &link_info[p];
    uint32_t now = now_ms();
    bool hb = pkt->type == PKT_HEARTBEAT;
    *rebooted = hb && L->had_heartbeat && pkt->remote_ms + 50 < L->last_hb_remote_ms;
    if (L->last_seq >= 0) {
        uint32_t silent = now - L->last_rx_ms;
        if (*rebooted) {
            LOG("P%d REBOOTED (up %lu ms, silent here %lu ms); reset cause:%s", p + 1,
                (unsigned long)pkt->remote_ms, (unsigned long)silent, reset_text(HB_RESET(pkt)));
        } else if (silent >= SILENCE_LOG_MS) {
            if (delta - 1 >= 2) {
                LOG("P%d silent %lu ms: %d packets lost on the air (RSSI %d dBm)", p + 1,
                    (unsigned long)silent, delta - 1, hb ? HB_RSSI(pkt) : L->rssi);
            } else {
                LOG("P%d silent %lu ms with no packets missing: the remote didn't send%s", p + 1,
                    (unsigned long)silent, hb ? "" : " (see its next heartbeat)");
            }
        }
    }
    if (hb) {
        if (!L->had_heartbeat) {
            LOG("P%d first heartbeat: up %lu ms, reset cause:%s, RSSI %d dBm", p + 1,
                (unsigned long)pkt->remote_ms, reset_text(HB_RESET(pkt)), HB_RSSI(pkt));
        }
        // The remote measures its own heartbeat spacing: a long one is its core 0 held up
        if (HB_GAP_MS(pkt) > 3 * HEARTBEAT_MS) {
            LOG("P%d says its heartbeat was %d ms late (its core 0 was held up)", p + 1,
                HB_GAP_MS(pkt) - HEARTBEAT_MS);
        }
        if (L->had_heartbeat && !*rebooted && HB_SEND_FAILS(pkt) != L->send_fails) {
            LOG("P%d says %u of its sends failed (it couldn't transmit: link or IP down)", p + 1,
                (unsigned)(uint16_t)(HB_SEND_FAILS(pkt) - L->send_fails));
        }
        L->rssi = HB_RSSI(pkt);
        L->send_fails = HB_SEND_FAILS(pkt);
        L->reset_cause = HB_RESET(pkt);
        L->last_hb_remote_ms = pkt->remote_ms;
        L->had_heartbeat = true;
    }
    L->last_rx_ms = now;
    L->last_seq = pkt->seq;
}

// The onboard LED: on for LED_PULSE_MS after each heartbeat received
static bool led_on = false;
static uint32_t led_off_ms = 0;

static void led_pulse(void)
{
    if (!led_on) cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
    led_on = true;
    led_off_ms = now_ms() + LED_PULSE_MS;
}

static PT_THREAD (protothread_led(struct pt *pt))
{
    PT_BEGIN(pt);
    while (1) {
        PT_YIELD_UNTIL(pt, led_on && (int32_t)(now_ms() - led_off_ms) >= 0);
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        led_on = false;
    }
    PT_END(pt);
}

// One line per heartbeat: its spacing at the remote (should be HEARTBEAT_MS),
// its spacing on arrival here, and packets lost (seq gaps) since the last one.
// A missing heartbeat shows as a long arrival gap; the lost count and the
// remote's own spacing say whether it was lost on the air or never sent.
static void log_heartbeat(int p, const tennis_pkt_t *pkt)
{
    static uint32_t last_rx_ms[2], last_remote_ms[2], last_lost[2];
    static bool seen[2];
    uint32_t now = now_ms();
    if (seen[p]) {
        hb_log("[%7lu] HB P%d seq %3u  remote +%4ld ms  here +%4lu ms  lost %lu  %d dBm\r\n",
               (unsigned long)now, p + 1, pkt->seq, (long)(pkt->remote_ms - last_remote_ms[p]),
               (unsigned long)(now - last_rx_ms[p]), (unsigned long)(rx_lost[p] - last_lost[p]), HB_RSSI(pkt));
    } else {
        hb_log("[%7lu] HB P%d seq %3u  first\r\n", (unsigned long)now, p + 1, pkt->seq);
    }
    seen[p] = true;
    last_rx_ms[p] = now;
    last_remote_ms[p] = pkt->remote_ms;
    last_lost[p] = rx_lost[p];
}

// Remote packets in, haptic requests out
static PT_THREAD (protothread_net(struct pt *pt))
{
    PT_BEGIN(pt);
    while (1) {
        PT_YIELD_UNTIL(pt, rx_tail != rx_head || !queue_is_empty(&haptic_queue));

        while (rx_tail != rx_head) {
            const rx_entry_t *e = &rx_ring[rx_tail];
            int p = e->pkt.player - 1;
            link_info_t *L = &link_info[p];
            remote_last_ms[p] = now_ms();
            ip_addr_copy(remote_addr[p], e->addr);
            if (!remote_seen[p]) {
                remote_seen[p] = true;
                LOG("P%d remote first heard from at %s", p + 1, ipaddr_ntoa(&e->addr));
            }
            // Swings and presses arrive up to EVENT_SENDS times with the same
            // seq: act on the first copy only
            int delta = L->last_seq < 0 ? 1 : ((e->pkt.seq - L->last_seq) & 0xff);
            if (delta == 0) {
                rx_tail = (rx_tail + 1) % RX_RING_SIZE;
                continue;
            }
            bool rebooted;
            log_link(p, &e->pkt, delta, &rebooted);
            // A forward jump is packets lost on the air (not after a reboot,
            // when seq starts over)
            if (!rebooted && delta > 1 && delta < 128) rx_lost[p] += delta - 1;
            rx_packets[p]++;
            if (e->pkt.type == PKT_HEARTBEAT) {
                led_pulse();
                if (LOG_HEARTBEATS) log_heartbeat(p, &e->pkt);
            }

            if (e->pkt.type == PKT_POSE) {
                float q[4], max_gyro;
                uint16_t flags;
                pose_unpack(&e->pkt, q, &max_gyro, &flags);
                critical_section_enter_blocking(&pose_lock);
                pose_in[p].q = (quat_t){ q[0], q[1], q[2], q[3] };
                pose_in[p].flags = flags;
                pose_in[p].max_gyro_dps = max_gyro;
                pose_in[p].rx_ms = now_ms();
                pose_in[p].fresh = true;
                critical_section_exit(&pose_lock);
            }
            if (e->pkt.type == PKT_SWING || e->pkt.type == PKT_BUTTON) {
                int16_t age = e->pkt.type == PKT_SWING ? SWING_AGE_MS(&e->pkt) : 0;
                // A real age is under ~250 ms (SWING_MAX_MS plus the resends); a
                // remote on firmware before 2026-12-03 sends its pitch here instead
                if (age < 0 || age > 500) age = 0;
                input_event_t in = { e->pkt.type, (uint8_t)p, e->pkt.peak_dps, e->pkt.aim_dps,
                                     e->rx_us - (uint64_t)age * 1000 };
                queue_try_add(&input_queue, &in);
                if (e->pkt.type == PKT_SWING) {
                    remote_last_swing_dps[p] = e->pkt.peak_dps;
                    LOG("P%d swing %d dps (%u mg), gyro X %d, peak %d ms before it arrived", p + 1,
                        e->pkt.peak_dps, e->pkt.peak_mg, e->pkt.aim_dps, age);
                } else {
                    LOG("P%d serve button", p + 1);
                }
            }
            rx_tail = (rx_tail + 1) % RX_RING_SIZE;
        }

        uint8_t hp;
        while (queue_try_remove(&haptic_queue, &hp)) remote_send_haptic(hp, HAPTIC_HIT_MS);
    }
    PT_END(pt);
}

// ==================================================
// === status (core 0)
// ==================================================
// Frame statistics from core 1, for the status line
static volatile uint32_t frame_count = 0, frame_us_max = 0, frame_overruns = 0;

// At 10 Hz: remote <-> auto changes, the access point's station list, and
// stalls of this core. Once a second: the status line.
static PT_THREAD (protothread_status(struct pt *pt))
{
    PT_BEGIN(pt);
    static uint32_t last_frames = 0, last_tick_ms = 0;
    static uint32_t last_packets[2] = { 0, 0 }, last_lost[2] = { 0, 0 };
    static bool was_connected[2] = { false, false };
    static int tick = 0, last_count = -1;
    static uint8_t last_macs[4 * 6];
    PT_INTERVAL_INIT();
    while (1) {
        PT_YIELD_INTERVAL(100000);
        uint32_t now = now_ms();
        // Core 0 runs the network: if this thread runs late, so did packet handling
        if (last_tick_ms && now - last_tick_ms > 300) LOG("console core 0 held up %lu ms", (unsigned long)(now - last_tick_ms - 100));
        last_tick_ms = now;

        for (int p = 0; p < 2; p++) {
            bool c = remote_connected(p);
            if (c != was_connected[p]) {
                if (c) LOG("P%d -> remote", p + 1);
                else LOG("P%d -> auto: nothing for %lu ms (last seq %d, RSSI %d dBm)", p + 1,
                         (unsigned long)(now - link_info[p].last_rx_ms), link_info[p].last_seq, link_info[p].rssi);
                was_connected[p] = c;
            }
        }

        if (++tick % 10 != 0) continue;

        // Stations joining and leaving the access point
        int count = 4;
        uint8_t macs[4 * 6];
        memset(macs, 0, sizeof(macs));
        cyw43_arch_lwip_begin();
        cyw43_wifi_ap_get_stas(&cyw43_state, &count, macs);
        cyw43_arch_lwip_end();
        ap_stations = count;
        if (count != last_count || memcmp(macs, last_macs, sizeof(macs)) != 0) {
            char list[4 * 18 + 1] = "";
            for (int i = 0; i < count && i < 4; i++) {
                const uint8_t *m = &macs[6 * i];
                snprintf(list + strlen(list), sizeof(list) - strlen(list), " %02x:%02x:%02x:%02x:%02x:%02x",
                         m[0], m[1], m[2], m[3], m[4], m[5]);
            }
            LOG("AP stations: %d%s", count, list);
            last_count = count;
            memcpy(last_macs, macs, sizeof(macs));
        }

        // Per remote: packets this second (110 expected: 100 poses, 10
        // heartbeats), lost this second (and since boot), and its RSSI. Per
        // racket: how much of it follows the remote (100% = all) and its
        // heading (0 = toward the net).
        uint32_t frames = frame_count;
        LOG("%d sta; P1 %s %lu/s lost %lu (%lu) %d dBm; P2 %s %lu/s lost %lu (%lu) %d dBm; "
            "racket P1 %d%% %+d deg, P2 %d%% %+d deg; "
            "rx ring max %lu dropped %lu; %lu fps, frame max %lu us, overruns %lu",
            count,
            remote_connected(0) ? "remote" : "auto", (unsigned long)(rx_packets[0] - last_packets[0]),
            (unsigned long)(rx_lost[0] - last_lost[0]), (unsigned long)rx_lost[0], link_info[0].rssi,
            remote_connected(1) ? "remote" : "auto", (unsigned long)(rx_packets[1] - last_packets[1]),
            (unsigned long)(rx_lost[1] - last_lost[1]), (unsigned long)rx_lost[1], link_info[1].rssi,
            track_pct[0], track_heading[0], track_pct[1], track_heading[1],
            (unsigned long)rx_high_water, (unsigned long)rx_dropped,
            (unsigned long)(frames - last_frames), (unsigned long)frame_us_max, (unsigned long)frame_overruns);
        for (int p = 0; p < 2; p++) { last_packets[p] = rx_packets[p]; last_lost[p] = rx_lost[p]; }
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

static void handle_game_events(void)
{
    game_event_t ev[SIM_MAX_EVENTS];
    int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
    for (int i = 0; i < n; i++) {
        switch (ev[i].type) {
        case EV_HIT:
            sound_play(SFX_HIT);
            // Buzz the hitter's remote on contact
            if (remote_connected(ev[i].player)) {
                uint8_t p = (uint8_t)ev[i].player;
                queue_try_add(&haptic_queue, &p);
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
            } else {
                // "Point at the screen and press serve": the racket's heading
                // is now toward the net. Any press re-centres, even one the
                // game ignores.
                racket_track_snap(&trackers[in.player]);
                sim_on_button(&sim, in.player);
            }
        }

        acc_us += start - last_us;
        float dt_s = (start - last_us) / 1e6f;
        last_us = start;
        if (acc_us > MAX_CATCHUP_STEPS * step_us) acc_us = MAX_CATCHUP_STEPS * step_us;
        while (acc_us >= step_us) {
            sim_step(&sim);
            handle_game_events();
            acc_us -= step_us;
        }

        // Racket tracking: take any new poses, then each player's racket as
        // their remote holds it, and how much of the drawn racket that is
        pose_in_t poses[2];
        critical_section_enter_blocking(&pose_lock);
        for (int p = 0; p < 2; p++) { poses[p] = pose_in[p]; pose_in[p].fresh = false; }
        critical_section_exit(&pose_lock);
        racket_override_t rackets[2];
        uint32_t now = now_ms();
        for (int p = 0; p < 2; p++) {
            if (poses[p].fresh)
                racket_track_pose(&trackers[p], poses[p].q, poses[p].flags, poses[p].max_gyro_dps, poses[p].rx_ms);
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
        }
        hud.stations = ap_stations;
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
  // initialize VGA (before the WiFi driver claims a PIO state machine)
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
  queue_init(&haptic_queue, sizeof(uint8_t), 8);
  critical_section_init(&pose_lock);
  racket_track_init(&trackers[0], (quat_t)RACKET_MOUNT_P1);
  racket_track_init(&trackers[1], (quat_t)RACKET_MOUNT_P2);
  srand(time_us_32());
  sim_init(&sim, remote_connected, rand01);
  render_init();
  // ################### END AI-GENERATED CODE ###################

  // ===== WiFi access point (from pico-examples access_point) =====
  if (cyw43_arch_init()) {
      printf("failed to initialise WiFi\n");
      return 1;
  }

  // ################## BEGIN AI-GENERATED CODE ##################
  const char *ap_name = TENNIS_SSID;
  const char *password = TENNIS_PASSWORD;
  // Off the driver's default channel 3 (see tennis_net.h)
  cyw43_wifi_ap_set_channel(&cyw43_state, TENNIS_AP_CHANNEL);
  // ################### END AI-GENERATED CODE ###################

  cyw43_arch_enable_ap_mode(ap_name, password, CYW43_AUTH_WPA2_AES_PSK);

  #if LWIP_IPV6
  #define IP(x) ((x).u_addr.ip4)
  #else
  #define IP(x) (x)
  #endif

  ip4_addr_t mask;
  ip4_addr_t gw;
  IP(gw).addr = PP_HTONL(CYW43_DEFAULT_IP_AP_ADDRESS);
  IP(mask).addr = PP_HTONL(CYW43_DEFAULT_IP_MASK);

  #undef IP

  // Start the dhcp server
  static dhcp_server_t dhcp_server;
  dhcp_server_init(&dhcp_server, &cyw43_state.netif[CYW43_ITF_AP], &gw, &mask);

  // ################## BEGIN AI-GENERATED CODE ##################
  remote_udp_init();
  // The LED flashes with each heartbeat received (protothread_led), so it
  // starts dark
  cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
  printf("Access point '%s' up at %s, channel %d, UDP port %d\n", ap_name, ip4addr_ntoa(&gw),
         TENNIS_AP_CHANNEL, TENNIS_UDP_PORT);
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
