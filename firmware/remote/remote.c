/**
 * ECE 5730 Final Project: tennis remote (one per player, Pico W).
 * Based on Hunter Adams' MPU6050 IMU demo (vha3@cornell.edu) and the
 * WiFi/UDP demo (Andrew McDonnell, Bruce Land).
 *
 * Joins the console's access point, samples the IMU at 1 kHz, runs a
 * complementary filter for orientation, detects swings from the total
 * acceleration, and sends a small UDP packet to the console for each swing,
 * serve-button press and heartbeat. The serve button also power-cycles the
 * IMU, which recovers one that has stopped answering.
 * Build tennis_remote_p1 or tennis_remote_p2; the only difference is PLAYER_ID.
 *
 * HARDWARE CONNECTIONS
 *  - GPIO 8  ---> MPU6050 SDA
 *  - GPIO 9  ---> MPU6050 SCL
 *  - GPIO 10 ---> MPU6050 VCC (the IMU runs off this pin, so it can be power-cycled)
 *  - GND     ---> MPU6050 GND
 *  - GPIO 15 ---> serve button ---> GND (internal pull-up)
 *  - GPIO 14 ---> haptic motor driver (transistor base/gate), active high
 *  - GPIO 2  ---> IMU ISR timing, for the oscilloscope
 *  - GPIO 0/1 --> UART0 TX/RX, 115200 baud, debug printout
 *
 * RESOURCES USED
 *  - Core 0: CYW43 + lwIP (background IRQ), protothreads for networking
 *  - Core 1: PWM slice 2 wrap interrupt at 1 kHz for the IMU (no PWM pins used);
 *    between interrupts, the IMU dashboard stream over USB (web/, the dashboard)
 *  - I2C0 at 400 kHz
 *  - GPIO 10 as the IMU's supply, 12 mA drive
 */

/*
AI-GENERATED CODE LABELLING

Regions between the BEGIN/END AI-GENERATED CODE banners were written by
Claude Code (Anthropic, Claude Opus 5.5) on 2026-10-31 while setting up the
project skeleton. The same banners mark the changes to mpu6050.c/.h (full-
scale ranges) and connect.h (retry loop, power save off).

Code OUTSIDE the banners is Hunter Adams' MPU6050 demo (the PWM-wrap IMU
interrupt and its configuration, the I2C setup) and the WiFi/UDP demo (the
receive-callback and send pattern), moved into this file.

On 2026-11-12 Claude Code (Anthropic, Claude Opus 5.5) moved the demo's I2C
setup and MPU6050 init from main() into core1_entry() (unchanged), so WiFi
comes first, and added the I2C pull-ups, the imu_ready flag and the once-a-
second WiFi/IMU status line (inside banners).

On 2026-11-13 Claude Code (Anthropic, Claude Opus 5.5) added the IMU
dashboard stream (low-pass in the ISR, the core 1 print loop, the swing
marks) and moved the demo's core 1 launch ahead of the WiFi join (inside
banners).

On 2026-11-19 Claude Code (Anthropic, Claude Opus 5.5) brought in the swing
logic Patrick tested on hardware in his single-board standalone build (itself
written with Claude Code): the swing detector on the total acceleration |a|,
with gyro X at the peak as the shot direction, the IMU power pin, the IMU
power cycle on the serve button, and the I2C bus clear (all inside banners).
The demo's I2C setup and MPU6050 init moved from core1_entry() into
imu_init(), and its PWM configuration into imu_irq_start(), both unchanged.

Later on 2026-11-19 Claude Code added the link diagnostics: timestamped WiFi
events, the reset cause, the heartbeat's diagnostic fields, and a once-a-second
summary of failed sends in place of the demo's printf on every failure; the
LED flash per heartbeat sent; and
the racket tracking: the Mahony filter (imu_filter.c) in place of the
complementary filter in the ISR, and PKT_POSE at POSE_HZ.

The complementary filter follows the form used in Lab 3.
*/

// Include standard libraries
#include <stdio.h>
#include <string.h>
#include <math.h>
// Include PICO libraries
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "pico/util/queue.h"
// Include hardware libraries
#include "hardware/pwm.h"
#include "hardware/irq.h"
#include "hardware/i2c.h"
#include "hardware/sync.h"
#include "hardware/clocks.h"
// ################## BEGIN AI-GENERATED CODE ##################
#include "hardware/watchdog.h"
#include "hardware/structs/vreg_and_chip_reset.h"
// ################### END AI-GENERATED CODE ###################
// LWIP libraries
#include "lwip/pbuf.h"
#include "lwip/udp.h"
// Include custom libraries
#include "connect.h"
#include "mpu6050.h"
// ################## BEGIN AI-GENERATED CODE ##################
#include "imu_filter.h"
// ################### END AI-GENERATED CODE ###################
#include "tennis_net.h"
#include "pt_cornell_rp2040_v1_4.h"

// ################## BEGIN AI-GENERATED CODE ##################
// The USB stdio driver, written to directly by the IMU dashboard
#include "pico/stdio_usb.h"
#include "pico/stdio/driver.h"

#ifndef PLAYER_ID
#error "PLAYER_ID must be 1 or 2 (set by the tennis_remote_p1/p2 targets)"
#endif

// Pins
#define SERVE_BUTTON_PIN 15
#define HAPTIC_PIN       14
#define ISR_GPIO         2
#define IMU_PWR_PIN      10   // the MPU6050's supply

// IMU sample period, set by the PWM wrap below (150 MHz / 25 / 6000 = 1 kHz)
#define IMU_DT 0.001f

// Swing detector (accelerometer only), from Patrick's hardware tests. Total
// acceleration |a| = sqrt(ax^2+ay^2+az^2) is about 1 g at rest. A swing starts
// when |a| rises above ACCEL_START_G and ends when it falls back below
// ACCEL_END_G, or after SWING_MAX_MS. Tune with the IMU dashboard's |a| trace.
#define ACCEL_START_G     2.0f
#define ACCEL_END_G       1.3f
#define ACCEL_FAST_G      4.0f    // peak |a| that counts as a full-power swing
#define SWING_MAX_MS      200
// Short, so a backswing that crosses ACCEL_START_G doesn't block the forward
// swing after it (the console ignores a swing while the ball is far away). A
// follow-through that fires a second swing is harmless: the hitter's swings
// are ignored until the ball comes back.
#define SWING_COOLDOWN_MS 100
// The swing's strength goes to the console as deg/s on the scale the game
// maps to ball speed (SWING_SLOW_DPS..SWING_FAST_DPS in firmware/game/game_const.h):
// peak |a| from ACCEL_START_G to ACCEL_FAST_G maps onto this range
#define DET_SLOW_DPS 300.0f
#define DET_FAST_DPS 1500.0f
// The shot's direction is gyro X at the peak |a|, sent as it is: the game
// decides left (+), right (-) or straight (AIM_DEADBAND_DPS)

// After switching the IMU's supply on, wait this long before talking to it
#define IMU_POWER_UP_MS 100

// The orientation filter (imu_filter.c) runs on every 1 kHz sample; every
// POSE_DECIMATE-th sample it publishes a pose for core 0 to send (POSE_HZ)
#define POSE_DECIMATE (1000 / POSE_HZ)

// IMU dashboard (web/): low-passed accel and gyro streamed over USB.
// The low-pass is Lab 3's first-order filter, x += (raw - x) >> shift, run on
// every 1 kHz sample. Shift 0 is unfiltered; Lab 3 used 5 on the accelerometer
// (time constant ~32 ms), which smooths a ~100 ms swing too much to read, so
// the default is lighter. The page can change it ("lpf N").
#define DASH_LPF_SHIFT_DEFAULT 3     // time constant ~8 ms
#define DASH_LPF_SHIFT_MAX     8
#define DASH_DECIMATE          2     // stream every 2nd sample: 500 Hz
#define DASH_RATE_HZ           (1000 / DASH_DECIMATE)
// ################### END AI-GENERATED CODE ###################

// Arrays in which raw measurements will be stored
fix15 acceleration[3], gyro[3];

// ################## BEGIN AI-GENERATED CODE ##################
// Pitch and roll from the orientation filter, degrees, for heartbeats and
// swing packets. Worked out by core 0 from each pose (a 32-bit float
// store/load can't tear).
volatile float pitch_deg = 0, roll_deg = 0 ;

// The orientation filter's state: core 1's ISR only
static imu_filter_t imu_f ;
// The latest pose, from the ISR (core 1) to the send thread (core 0) through a
// sequence counter: odd while the ISR is writing, so a reader that sees it
// odd, or changed by the time it's done copying, tries again
typedef struct {
    quat_t   q ;
    uint32_t sample_ms ;
    float    max_gyro_dps ;
    uint16_t flags ;
} pose_snap_t ;
static volatile uint32_t pose_seq = 0 ;
static pose_snap_t pose_snap ;
// Longest ISR run this second, us (the budget is the 1000 us period)
static volatile uint32_t isr_us_max = 0 ;
// Latest total acceleration (g) and gyro X (deg/s), for the printout
volatile float accel_mag_g = 0, gyro_x_dps = 0 ;
// Set by core 1 once the MPU6050 has answered its init writes; stays false if
// the I2C bus is stuck, which the status line reports
volatile bool imu_ready = false ;
// WHO_AM_I value the MPU6050 returned at init, or -1 if the I2C transfer failed
volatile int imu_who_am_i = -1 ;
// Why the IMU didn't answer, checked by imu_init (core 1) and reported on the
// status line. With the RP2040's pull-downs on SDA/SCL, a line only reads high
// if the breakout's pull-ups (powered from its VCC) hold it up, so:
//   imu_sda_up/scl_up    the line is wired to a powered breakout
//   imu_sda_off/scl_off  the same with GP10 switched off for a moment: low
//                        means GP10 is what powers the breakout
// plus the supply pin's real level and every address that answered a scan
volatile int imu_pwr_level = -1, imu_sda_up = -1, imu_scl_up = -1, imu_sda_off = -1, imu_scl_off = -1 ;
// A bit-banged address probe for 0x68 and 0x69, on SDA/SCL as wired and with
// the two swapped: bit 0 = 0x68 answered, bit 1 = 0x69
volatile int imu_bb_normal = -1, imu_bb_swapped = -1 ;
#define IMU_SCAN_MAX 4
volatile uint8_t imu_found[IMU_SCAN_MAX] ;
volatile int imu_found_n = -1 ;   // -1 = not scanned
// Set by core 0 when the serve button is pressed; core 1 power-cycles the IMU
// and counts it in imu_power_cycles
volatile bool imu_power_cycle_request = false ;
volatile uint32_t imu_power_cycles = 0 ;

// Swing events from the core 1 ISR to the core 0 send thread
queue_t swing_queue ;

// ---- IMU dashboard state (all on core 1: the ISR fills dash_queue, the
// core 1 loop prints it) ----
// Low-passed accel (g) and gyro (deg/s), fix15, updated every ISR
static fix15 accel_lp[3], gyro_lp[3] ;
static volatile int dash_lpf_shift = DASH_LPF_SHIFT_DEFAULT ;
// True while a page has asked for the stream; cleared when USB disconnects
static volatile bool dash_streaming = false ;
// ISR sample counter: one tick per 1 kHz IMU sample, the stream's time base
static volatile uint32_t imu_tick = 0 ;

enum { DASH_SAMPLE, DASH_SWING } ;
typedef struct {
    uint8_t  kind ;
    uint32_t tick ;      // imu_tick of the sample, or of the swing's peak
    fix15    v[6] ;      // sample: ax ay az (g), gx gy gz (deg/s)
                         // swing: v[0] = strength deg/s, v[1] = duration ms,
                         // v[2] = peak |a| mg, v[3] = gyro X deg/s (plain ints)
} dash_entry_t ;
static queue_t dash_queue ;
static uint32_t dash_dropped = 0 ;   // entries lost because the queue was full

// Serve button event, set by the button thread, cleared by the send thread
volatile bool button_event = false ;

// UDP: one PCB for sending to and receiving from the console
static struct udp_pcb *remote_pcb ;
static ip_addr_t console_addr ;
// ################## BEGIN AI-GENERATED CODE ##################
// For the status line: UDP packets handed to lwIP, and ones it refused
static uint32_t packets_sent = 0, packets_failed = 0 ;
// Link diagnostics, also sent to the console in each heartbeat (tennis_net.h)
static volatile int32_t link_rssi = 0 ;   // dBm, updated once a second
static uint16_t reset_cause = 0 ;         // TENNIS_RESET_* bits, read at boot
static int last_send_err = 0 ;            // lwIP error of the last failed send
static uint32_t hb_max_gap_ms = 0 ;       // longest gap between heartbeats this second

// The onboard LED (on the WiFi chip) flashes for LED_PULSE_MS each time a
// heartbeat is sent successfully, so a missing heartbeat is a missing flash.
// While joining WiFi, connect.h uses it to show the join instead.
#define LED_PULSE_MS 30

// Timestamped event line: [ms since boot] P<n> ...
#define LOG(fmt, ...) printf("[%7lu] P%d " fmt "\n", (unsigned long)to_ms_since_boot(get_absolute_time()), \
                             PLAYER_ID, ##__VA_ARGS__)

static const char *lwip_err_name(int e)
{
    switch (e) {
    case ERR_MEM: return "out of memory" ;
    case ERR_BUF: return "buffer error" ;
    case ERR_RTE: return "no route (no IP / link down)" ;
    case ERR_IF:  return "netif error" ;
    case ERR_CONN: return "not connected" ;
    case ERR_ARG: return "bad argument" ;
    default: return "other" ;
    }
}
// ################### END AI-GENERATED CODE ###################
static uint8_t tx_seq = 0 ;

// ==================================================
// Swing detector state, only touched by the ISR
enum { SWING_IDLE, SWING_ACTIVE, SWING_COOLDOWN } ;
static int swing_state = SWING_IDLE ;
static float swing_peak_g, swing_peak_gyro_x ;
static uint32_t swing_start_ms, swing_peak_ms, swing_cooldown_until ;

// Patrick's detector: a swing is a burst of total acceleration. Its strength
// is the peak |a|, and its direction is gyro X at that peak.
static void detect_swing(float accel_mag, float gyro_x, uint32_t now_ms)
{
    switch (swing_state) {
    case SWING_IDLE:
        if (accel_mag > ACCEL_START_G) {
            swing_state = SWING_ACTIVE ;
            swing_peak_g = accel_mag ;
            swing_peak_gyro_x = gyro_x ;
            swing_start_ms = swing_peak_ms = now_ms ;
        }
        break ;
    case SWING_ACTIVE:
        if (accel_mag > swing_peak_g) {
            swing_peak_g = accel_mag ;
            swing_peak_gyro_x = gyro_x ;
            swing_peak_ms = now_ms ;
        }
        if (accel_mag < ACCEL_END_G || (now_ms - swing_start_ms) > SWING_MAX_MS) {
            // Peak |a| becomes the swing's strength, on the deg/s scale the game expects
            float s = (swing_peak_g - ACCEL_START_G) / (ACCEL_FAST_G - ACCEL_START_G) ;
            if (s < 0) s = 0 ;
            if (s > 1) s = 1 ;
            float dps = DET_SLOW_DPS + s * (DET_FAST_DPS - DET_SLOW_DPS) ;
            uint16_t duration = (uint16_t)(now_ms - swing_start_ms) ;
            uint16_t peak_mg = (uint16_t)(swing_peak_g * 1000.0f) ;

            // Hand the swing to core 0. The timestamp is the moment of peak
            // |a|, the best guess at the contact time.
            tennis_pkt_t pkt = {
                .type = PKT_SWING,
                .remote_ms = swing_peak_ms,
                .peak_dps = (int16_t)dps,
                .duration_ms = duration,
                .roll_cdeg = (int16_t)(roll_deg * 100),   // pitch_cdeg: SWING_AGE_MS, set when sent
                .aim_dps = (int16_t)swing_peak_gyro_x,
                .peak_mg = peak_mg,
            } ;
            queue_try_add(&swing_queue, &pkt) ;
            // Mark the swing on the dashboard, at the sample of peak |a|
            if (dash_streaming) {
                dash_entry_t mark = { .kind = DASH_SWING, .tick = imu_tick - (now_ms - swing_peak_ms) } ;
                mark.v[0] = (fix15)dps ;
                mark.v[1] = (fix15)duration ;
                mark.v[2] = (fix15)peak_mg ;
                mark.v[3] = (fix15)swing_peak_gyro_x ;
                if (!queue_try_add(&dash_queue, &mark)) dash_dropped++ ;
            }
            swing_state = SWING_COOLDOWN ;
            swing_cooldown_until = now_ms + SWING_COOLDOWN_MS ;
        }
        break ;
    case SWING_COOLDOWN:
        if ((int32_t)(now_ms - swing_cooldown_until) >= 0) swing_state = SWING_IDLE ;
        break ;
    }
}
// ################### END AI-GENERATED CODE ###################

// Some paramters for PWM
#define WRAPVAL 6000
#define CLKDIV  25.0
uint slice_num ;
// ################## BEGIN AI-GENERATED CODE ##################
static bool imu_irq_running = false ;   // core 1 only
// ################### END AI-GENERATED CODE ###################

// Interrupt service routine
void on_pwm_wrap() {

    // Clear the interrupt flag that brought us here
    pwm_clear_irq(pwm_gpio_to_slice_num(5));
    gpio_put(ISR_GPIO, 1) ;
    // ################## BEGIN AI-GENERATED CODE ##################
    uint32_t isr_start_us = time_us_32() ;
    // ################### END AI-GENERATED CODE ###################

    // Read the IMU
    // NOTE! This is in 15.16 fixed point. Accel in g's, gyro in deg/s
    // If you want these values in floating point, call fix2float15() on
    // the raw measurements.
    mpu6050_read_raw(acceleration, gyro);

    // ################## BEGIN AI-GENERATED CODE ##################
    // The RP2040's Cortex-M0+ has no FPU, so these floats run in software.
    // The status line reports this ISR's longest run each second (and
    // ISR_GPIO shows it on a scope); it must stay well under the 1 ms period.
    float ax = fix2float15(acceleration[0]) ;
    float ay = fix2float15(acceleration[1]) ;
    float az = fix2float15(acceleration[2]) ;
    float gx = fix2float15(gyro[0]) ;
    float gy = fix2float15(gyro[1]) ;
    float gz = fix2float15(gyro[2]) ;

    // Orientation: a Mahony filter (imu_filter.c), replacing the pitch/roll
    // complementary filter. Every POSE_DECIMATE-th sample, publish a pose.
    imu_filter_update(&imu_f, ax, ay, az, gx, gy, gz, IMU_DT) ;
    static int pose_count = 0 ;
    if (++pose_count >= POSE_DECIMATE && imu_f.started) {
        pose_count = 0 ;
        float max_gyro ;
        uint16_t flags = imu_filter_take_flags(&imu_f, &max_gyro) ;
        if (swing_state == SWING_ACTIVE) flags |= POSE_SWING_ACTIVE ;
        pose_seq++ ;   // odd: writing
        __dmb() ;
        pose_snap.q = imu_f.q ;
        pose_snap.sample_ms = to_ms_since_boot(get_absolute_time()) ;
        pose_snap.max_gyro_dps = max_gyro ;
        pose_snap.flags = flags ;
        __dmb() ;
        pose_seq++ ;   // even: done
    }

    float accel_mag = sqrtf(ax*ax + ay*ay + az*az) ;
    accel_mag_g = accel_mag ;
    gyro_x_dps = gx ;
    detect_swing(accel_mag, gx, to_ms_since_boot(get_absolute_time())) ;

    // Dashboard: Lab 3's first-order low-pass on all six axes, every sample
    // (so the filter's time constant doesn't depend on the stream rate), then
    // every DASH_DECIMATE-th sample goes to the core 1 loop for printing.
    // >> on a negative fix15 is an arithmetic shift in GCC, as in Lab 3.
    int shift = dash_lpf_shift ;
    for (int i = 0 ; i < 3 ; i++) {
        accel_lp[i] += (acceleration[i] - accel_lp[i]) >> shift ;
        gyro_lp[i]  += (gyro[i] - gyro_lp[i]) >> shift ;
    }
    imu_tick++ ;
    if (dash_streaming && imu_tick % DASH_DECIMATE == 0) {
        dash_entry_t s = { .kind = DASH_SAMPLE, .tick = imu_tick } ;
        for (int i = 0 ; i < 3 ; i++) {
            s.v[i] = accel_lp[i] ;
            s.v[3 + i] = gyro_lp[i] ;
        }
        if (!queue_try_add(&dash_queue, &s)) dash_dropped++ ;
    }
    uint32_t isr_us = time_us_32() - isr_start_us ;
    if (isr_us > isr_us_max) isr_us_max = isr_us ;
    // ################### END AI-GENERATED CODE ###################

    gpio_put(ISR_GPIO, 0) ;
}

// ################## BEGIN AI-GENERATED CODE ##################
// ==================================================
// === networking (core 0)
// ==================================================
static int64_t haptic_off(alarm_id_t id, void *user_data)
{
    gpio_put(HAPTIC_PIN, 0) ;
    return 0 ; // don't reschedule
}

// Runs in the lwIP background interrupt: keep it short
static void udp_recv_callback(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                              const ip_addr_t *addr, u16_t port)
{
    if (p == NULL) return ;
    tennis_pkt_t pkt ;
    if (p->tot_len == sizeof(pkt)) {
        pbuf_copy_partial(p, &pkt, sizeof(pkt), 0) ;
        if (pkt.magic == TENNIS_MAGIC && pkt.type == PKT_HAPTIC) {
            gpio_put(HAPTIC_PIN, 1) ;
            add_alarm_in_ms(pkt.duration_ms, haptic_off, NULL, true) ;
        }
    }
    pbuf_free(p) ;
}

static void remote_udp_init(void)
{
    // The console's DHCP server hands out its own address as the gateway
    ip_addr_copy_from_ip4(console_addr, *netif_ip_gw4(netif_default)) ;

    cyw43_arch_lwip_begin() ;
    remote_pcb = udp_new_ip_type(IPADDR_TYPE_ANY) ;
    if (remote_pcb == NULL || udp_bind(remote_pcb, IP_ANY_TYPE, TENNIS_UDP_PORT) != ERR_OK) {
        printf("UDP setup failed\n") ;
    } else {
        udp_recv(remote_pcb, udp_recv_callback, NULL) ;
    }
    cyw43_arch_lwip_end() ;
}

// Fill in the header fields and send one packet to the console
// ################## BEGIN AI-GENERATED CODE ##################
// Give a new packet its header: a resent copy keeps the same seq, so the
// console can tell it's a duplicate
static void stamp_packet(tennis_pkt_t *pkt)
{
    pkt->magic = TENNIS_MAGIC ;
    pkt->player = PLAYER_ID ;
    pkt->seq = tx_seq++ ;
}
// ################### END AI-GENERATED CODE ###################

static void send_packet(tennis_pkt_t *pkt)
{
    // lwIP calls from thread context must hold the lwIP lock in threadsafe_background mode
    cyw43_arch_lwip_begin() ;
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, sizeof(*pkt), PBUF_RAM) ;
    if (p != NULL) {
        memcpy(p->payload, pkt, sizeof(*pkt)) ;
        err_t er = udp_sendto(remote_pcb, p, &console_addr, TENNIS_UDP_PORT) ;
        pbuf_free(p) ;
        // ################## BEGIN AI-GENERATED CODE ##################
        // Failures are summed up once a second by protothread_print, not
        // printed one by one (10 a second while the link is down)
        if (er == ERR_OK) packets_sent++ ; else { packets_failed++ ; last_send_err = er ; }
        // ################### END AI-GENERATED CODE ###################
    } else {
        // ################## BEGIN AI-GENERATED CODE ##################
        packets_failed++ ;
        last_send_err = ERR_MEM ;
        // ################### END AI-GENERATED CODE ###################
    }
    cyw43_arch_lwip_end() ;
}

// Sends swings as soon as core 1 detects them, button presses, and a heartbeat.
// Swings and presses go out EVENT_SENDS times (same seq), EVENT_RESEND_MS
// apart, so one lost packet doesn't lose the swing.
static PT_THREAD (protothread_send(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static uint32_t next_heartbeat_ms = 0, last_heartbeat_ms = 0 ;
    static tennis_pkt_t pkt, event ;
    static int sends ;
    static bool have_event ;
    static uint32_t pose_seq_sent = 0 ;
    static bool bias_announced = false ;
    static bool led_on = false ;
    static uint32_t led_off_ms = 0 ;

    // Joined: the LED now shows heartbeats, so start dark
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;

    while (1) {
        PT_YIELD_UNTIL(pt, !queue_is_empty(&swing_queue) || button_event || pose_seq != pose_seq_sent ||
                           to_ms_since_boot(get_absolute_time()) >= next_heartbeat_ms ||
                           (led_on && to_ms_since_boot(get_absolute_time()) >= led_off_ms)) ;

        if (led_on && to_ms_since_boot(get_absolute_time()) >= led_off_ms) {
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;
            led_on = false ;
        }

        // A new pose from the ISR: copy it (retrying if the ISR wrote it
        // meanwhile) and send it
        uint32_t seq_now = pose_seq ;
        if (seq_now != pose_seq_sent && !(seq_now & 1)) {
            pose_snap_t snap ;
            uint32_t s1, s2 ;
            do {
                s1 = pose_seq ;
                __dmb() ;
                snap = pose_snap ;
                __dmb() ;
                s2 = pose_seq ;
            } while ((s1 & 1) || s1 != s2) ;
            pose_seq_sent = s2 ;
            float p, r ;
            imu_filter_pitch_roll(snap.q, &p, &r) ;
            pitch_deg = p ;
            roll_deg = r ;
            memset(&pkt, 0, sizeof(pkt)) ;
            pkt.type = PKT_POSE ;
            pkt.remote_ms = snap.sample_ms ;
            pose_pack(&pkt, snap.q.w, snap.q.x, snap.q.y, snap.q.z, snap.max_gyro_dps, snap.flags) ;
            stamp_packet(&pkt) ;
            send_packet(&pkt) ;
            // The first still second measures the gyro bias: the racket shows
            // the remote's real direction from here on. Buzz to say so.
            if ((snap.flags & POSE_BIAS_VALID) && !bias_announced) {
                bias_announced = true ;
                LOG("gyro bias measured: racket tracking ready") ;
                gpio_put(HAPTIC_PIN, 1) ;
                add_alarm_in_ms(150, haptic_off, NULL, true) ;
            }
        }

        have_event = false ;
        if (queue_try_remove(&swing_queue, &event)) {
            have_event = true ;
            printf("SWING %d dps (peak %u mg), gyro X %d dps, %u ms\n",
                   event.peak_dps, event.peak_mg, event.aim_dps, event.duration_ms) ;
        } else if (button_event) {
            button_event = false ;
            memset(&event, 0, sizeof(event)) ;
            event.type = PKT_BUTTON ;
            event.remote_ms = to_ms_since_boot(get_absolute_time()) ;
            have_event = true ;
        }
        if (have_event) {
            stamp_packet(&event) ;
            for (sends = 0 ; sends < EVENT_SENDS ; sends++) {
                if (sends > 0) PT_YIELD_usec(EVENT_RESEND_MS * 1000) ;
                if (event.type == PKT_SWING)
                    SWING_AGE_MS(&event) = (int16_t)(to_ms_since_boot(get_absolute_time()) - event.remote_ms) ;
                send_packet(&event) ;
            }
        }

        uint32_t now = to_ms_since_boot(get_absolute_time()) ;
        if (now >= next_heartbeat_ms) {
            next_heartbeat_ms = now + HEARTBEAT_MS ;
            // A late heartbeat means this core was held up (a blocking printf,
            // an lwIP call): the console sees silence even with a good link
            uint32_t gap = last_heartbeat_ms ? now - last_heartbeat_ms : HEARTBEAT_MS ;
            last_heartbeat_ms = now ;
            if (gap > hb_max_gap_ms) hb_max_gap_ms = gap ;
            if (gap > 3 * HEARTBEAT_MS) LOG("heartbeat %lu ms late: core 0 was held up", (unsigned long)(gap - HEARTBEAT_MS)) ;
            memset(&pkt, 0, sizeof(pkt)) ;
            pkt.type = PKT_HEARTBEAT ;
            pkt.remote_ms = now ;
            pkt.pitch_cdeg = (int16_t)(pitch_deg * 100) ;
            pkt.roll_cdeg = (int16_t)(roll_deg * 100) ;
            HB_RSSI(&pkt) = (int16_t)link_rssi ;
            HB_RESET(&pkt) = reset_cause ;
            HB_GAP_MS(&pkt) = (int16_t)(gap > 32767 ? 32767 : gap) ;
            HB_SEND_FAILS(&pkt) = (uint16_t)packets_failed ;
            stamp_packet(&pkt) ;
            uint32_t failed_before = packets_failed ;
            send_packet(&pkt) ;
            // Flash only for a heartbeat that went out: no flash = not sent
            if (packets_failed == failed_before) {
                cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1) ;
                led_on = true ;
                led_off_ms = now + LED_PULSE_MS ;
            }
        }
    }
    PT_END(pt) ;
}

// Debounced serve button, polled every 10 ms. Each press sends PKT_BUTTON
// (the serve) and asks core 1 to power-cycle the IMU, as in Patrick's
// standalone build: a press recovers an IMU that has stopped answering. The
// IMU is out for about 0.4 s, while the serve is in the air.
static PT_THREAD (protothread_button(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static bool was_pressed = false ;
    while (1) {
        PT_YIELD_usec(10000) ;
        bool pressed = !gpio_get(SERVE_BUTTON_PIN) ;
        if (pressed && !was_pressed) {
            button_event = true ;
            imu_power_cycle_request = true ;
        }
        was_pressed = pressed ;
    }
    PT_END(pt) ;
}

// What imu_init found when the IMU didn't answer, and the likeliest cause
static void imu_print_check(void)
{
    char found[32] = "nothing" ;
    int n = imu_found_n ;
    for (int i = 0, len = 0 ; i < n ; i++)
        len += snprintf(found + len, sizeof(found) - len, "%s0x%02x", i ? " " : "", imu_found[i]) ;
    const char *why ;
    if (n < 0)
        why = "not checked yet" ;
    else if (imu_pwr_level == 0)
        why = "GP10 (the IMU's supply) reads low while driven high: shorted or overloaded" ;
    else if (!imu_sda_up && !imu_scl_up)
        why = "neither line is pulled up: the breakout has no power (VCC to GP10, GND) or SDA/SCL aren't connected" ;
    else if (!imu_sda_up)
        why = "SDA isn't pulled up: the SDA wire (GP8, pin 11) isn't connected to the breakout" ;
    else if (!imu_scl_up)
        why = "SCL isn't pulled up: the SCL wire (GP9, pin 12) isn't connected to the breakout" ;
    else if (imu_bb_swapped > 0)
        why = "it answers with SDA and SCL swapped: swap the wires on GP8 (pin 11) and GP9 (pin 12)" ;
    else if (imu_bb_normal > 0)
        why = "it answers a bit-banged probe but not the I2C peripheral: a firmware problem, tell Claude" ;
    else if (n > 0)
        why = "something answers, but not at 0x68: an MPU6050 with AD0 high is at 0x69" ;
    else if (imu_sda_off || imu_scl_off)
        why = "the breakout has power (not from GP10: VCC on 3V3?) and both lines reach it, but nothing answers "
              "either way round: check its GND wire, else the MPU6050 is dead" ;
    else
        why = "GP10 powers the breakout and both lines reach it, but nothing answers either way round: "
              "check its GND wire, else the MPU6050 is dead (try another breakout)" ;
    printf("P%d IMU check: GP10 %s; SDA %s, SCL %s with GP10 on; SDA %s, SCL %s with it off; I2C scan found %s; "
           "bit-banged probe 0x68/0x69 as wired %d, swapped %d -> %s\n",
           PLAYER_ID, imu_pwr_level ? "high" : "LOW",
           imu_sda_up ? "high" : "low", imu_scl_up ? "high" : "low",
           imu_sda_off ? "high" : "low", imu_scl_off ? "high" : "low",
           n > 0 ? found : "nothing", imu_bb_normal, imu_bb_swapped, why) ;
}

// Orientation printout at 10 Hz, for the week 1 checkoff
static PT_THREAD (protothread_print(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static int n = 0 ;
    static uint32_t cycles_seen = 0 ;
    static int last_link = -100, last_tcpip = -100 ;
    static uint32_t last_ip = 0, fails_reported = 0 ;
    while (1) {
        PT_YIELD_usec(100000) ;
        // WiFi events, as they happen (polled at 10 Hz): the radio's join state,
        // the IP layer's state, and the address
        int link_now = cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) ;
        int tcpip_now = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) ;
        uint32_t ip_now = ip4_addr_get_u32(netif_ip4_addr(netif_default)) ;
        if (link_now != last_link || tcpip_now != last_tcpip || ip_now != last_ip) {
            LOG("WiFi radio: %s, IP layer: %s, IP %s, RSSI %ld dBm",
                wifi_link_name(link_now), tcpip_link_name(tcpip_now), ip4addr_ntoa(netif_ip4_addr(netif_default)),
                (long)link_rssi) ;
            last_link = link_now ;
            last_tcpip = tcpip_now ;
            last_ip = ip_now ;
        }
        // Failed sends, summed up once a second
        if (n % 10 == 0 && packets_failed != fails_reported) {
            LOG("%lu sends failed in the last second (last: %d, %s)",
                (unsigned long)(packets_failed - fails_reported), last_send_err, lwip_err_name(last_send_err)) ;
            fails_reported = packets_failed ;
        }
        // Report each IMU power cycle once it's done
        if (imu_power_cycles != cycles_seen) {
            cycles_seen = imu_power_cycles ;
            printf("P%d IMU power-cycled: %s (WHO_AM_I %d)\n", PLAYER_ID,
                   imu_ready ? "ready" : "NOT RESPONDING", imu_who_am_i) ;
        }
        // Once a second, the WiFi link and IMU state (also the first thing to
        // check when the console doesn't see this remote)
        if (n++ % 10 == 0) {
            int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) ;
            int32_t rssi = 0 ;
            cyw43_arch_lwip_begin() ;
            if (cyw43_wifi_get_rssi(&cyw43_state, &rssi) == 0) link_rssi = rssi ;
            cyw43_arch_lwip_end() ;
            printf("[%7lu] P%d WiFi %s, RSSI %ld dBm, IP %s, sent %lu packets (%lu failed), "
                   "longest heartbeat gap %lu ms, IMU ISR max %lu us, IMU %s (WHO_AM_I %d)\n",
                   (unsigned long)to_ms_since_boot(get_absolute_time()), PLAYER_ID,
                   link == CYW43_LINK_UP ? "up" : link == CYW43_LINK_JOIN ? "joined, no IP" :
                   link == CYW43_LINK_NOIP ? "no IP" : link == CYW43_LINK_BADAUTH ? "bad password" :
                   link == CYW43_LINK_NONET ? "network not found" : "down",
                   (long)rssi, ip4addr_ntoa(netif_ip_addr4(netif_default)),
                   (unsigned long)packets_sent, (unsigned long)packets_failed,
                   (unsigned long)hb_max_gap_ms, (unsigned long)isr_us_max, imu_ready ? "ready" : "NOT RESPONDING (check SDA GP8 / SCL GP9 / VCC GP10 / GND; serve button retries)",
                   imu_who_am_i) ;
            hb_max_gap_ms = 0 ;
            isr_us_max = 0 ;
            if (!imu_ready) imu_print_check() ;
        }
        // The dashboard plots these itself, so don't flood its log
        if (imu_ready && !dash_streaming) {
            printf("P%d pitch %7.1f  roll %7.1f  |a| %5.2f g  gyro X %7.1f dps\n",
                   PLAYER_ID, pitch_deg, roll_deg, accel_mag_g, gyro_x_dps) ;
        }
    }
    PT_END(pt) ;
}
// ################### END AI-GENERATED CODE ###################

// ################## BEGIN AI-GENERATED CODE ##################
// ==================================================
// === IMU dashboard (core 1)
// ==================================================
// The dashboard (web/) talks to this over the remote's USB serial port. Lines from
// the remote that start with '$' are data; everything else is ordinary
// printf text, which the page shows as a log:
//   $I,<tick>,<ax>,<ay>,<az>,<gx>,<gy>,<gz>   low-passed sample; accel in mg,
//                                             gyro in 0.1 deg/s, tick = 1 ms
//   $S,<tick>,<strength dps>,<duration ms>,<peak mg>,<gyro X dps>
//                                             the swing detector fired; tick of the peak |a|
//   $C,<player>,<rate Hz>,<lpf shift>,<gyro FS dps>,<accel FS g>,
//      <start mg>,<end mg>,<fast mg>,<dropped>   settings, every second
// Commands from the page, one per line:
//   imu 1 | imu 0     start or stop the stream
//   lpf <0..8>        low-pass shift
//
// The data lines go to the USB driver directly (one call per batch, so a
// batch is never split), not through printf: printf also writes to the UART
// at 115200 baud, which can't keep up with 500 lines a second. A printf from
// core 0 may still land in the middle of a text line, so the page treats a
// '$' anywhere in a line as the start of a data record.

static void dash_write(const char *s, int len)
{
    if (len > 0) stdio_usb.out_chars(s, len) ;
}

static int dash_format_config(char *buf, int size)
{
    return snprintf(buf, size, "$C,%d,%d,%d,%d,%d,%d,%d,%d,%lu\n",
                    PLAYER_ID, DASH_RATE_HZ, dash_lpf_shift, GYRO_FS_DPS, ACCEL_FS_G,
                    (int)(ACCEL_START_G * 1000), (int)(ACCEL_END_G * 1000), (int)(ACCEL_FAST_G * 1000),
                    (unsigned long)dash_dropped) ;
}

static void dash_command(const char *line)
{
    char buf[96] ;
    int n ;
    if (sscanf(line, "imu %d", &n) == 1) {
        if (n && !dash_streaming) {
            dash_entry_t e ;
            while (queue_try_remove(&dash_queue, &e)) ;   // nothing stale from a previous stream
            dash_dropped = 0 ;
        }
        dash_streaming = (n != 0) ;
    } else if (sscanf(line, "lpf %d", &n) == 1 && n >= 0 && n <= DASH_LPF_SHIFT_MAX) {
        dash_lpf_shift = n ;
    } else {
        int len = snprintf(buf, sizeof(buf), "dashboard: unknown command '%.40s'\n", line) ;
        dash_write(buf, len < (int)sizeof(buf) ? len : (int)sizeof(buf) - 1) ;
        return ;
    }
    dash_write(buf, dash_format_config(buf, sizeof(buf))) ;
}

// Collect command bytes from USB; returns when nothing more is waiting
static void dash_read_commands(void)
{
    static char line[48] ;
    static int len = 0 ;
    char chunk[16] ;
    int n ;
    while ((n = stdio_usb.in_chars(chunk, sizeof(chunk))) > 0) {
        for (int i = 0 ; i < n ; i++) {
            char c = chunk[i] ;
            if (c == '\n' || c == '\r') {
                if (len > 0) {
                    line[len] = 0 ;
                    dash_command(line) ;
                }
                len = 0 ;
            } else if (len < (int)sizeof(line) - 1) {
                line[len++] = c ;
            }
        }
    }
}

// Format queued samples and swing marks, several lines per USB write
static void dash_print_queued(void)
{
    static char out[512] ;
    int used = 0 ;
    dash_entry_t e ;
    // Stop with room for one more line (the longest is under 64 characters)
    while (used < (int)sizeof(out) - 64 && queue_try_remove(&dash_queue, &e)) {
        if (e.kind == DASH_SAMPLE) {
            // fix15 -> mg and 0.1 deg/s. Fits in 32 bits: 16 g * 2^16 * 1000
            // and 2000 deg/s * 2^16 * 10 are both under 2^31.
            used += snprintf(out + used, sizeof(out) - used, "$I,%lu,%d,%d,%d,%d,%d,%d\n",
                             (unsigned long)e.tick,
                             (int)((e.v[0] * 1000) >> 16), (int)((e.v[1] * 1000) >> 16), (int)((e.v[2] * 1000) >> 16),
                             (int)((e.v[3] * 10) >> 16), (int)((e.v[4] * 10) >> 16), (int)((e.v[5] * 10) >> 16)) ;
        } else {
            used += snprintf(out + used, sizeof(out) - used, "$S,%lu,%d,%d,%d,%d\n",
                             (unsigned long)e.tick, (int)e.v[0], (int)e.v[1], (int)e.v[2], (int)e.v[3]) ;
        }
    }
    dash_write(out, used) ;
}

static void imu_power_cycle(void) ;

// Core 1's main loop, between IMU interrupts
static void dash_loop(void)
{
    uint32_t next_config_ms = 0 ;
    while (1) {
        // The serve button asks for this from core 0. It has to run here: the
        // IMU interrupt belongs to core 1.
        if (imu_power_cycle_request) {
            imu_power_cycle_request = false ;
            imu_power_cycle() ;
        }
        if (!stdio_usb_connected()) {
            dash_streaming = false ;   // the page closed the port; don't stream to the next one unasked
        } else {
            dash_read_commands() ;
            if (dash_streaming) {
                dash_print_queued() ;
                uint32_t now = to_ms_since_boot(get_absolute_time()) ;
                if ((int32_t)(now - next_config_ms) >= 0) {
                    next_config_ms = now + 1000 ;
                    char buf[96] ;
                    dash_write(buf, dash_format_config(buf, sizeof(buf))) ;
                }
            }
        }
        // About one sample per pass at 500 Hz; the queue absorbs USB hiccups
        busy_wait_us_32(1000) ;
    }
}
// ################### END AI-GENERATED CODE ###################

// ################## BEGIN AI-GENERATED CODE ##################
// ==================================================
// === IMU power and setup (core 1), from Patrick's standalone build
// ==================================================
// Release an I2C bus a peripheral is holding (SDA stuck low after a reset
// mid-transfer): clock SCL until SDA is released, then send a STOP. Pins are
// released (input) for high and driven only low, so the pull-ups do the rest.
#define I2C_CLEAR_HALF_PERIOD_US 5  // 100 kHz

static void i2c_bus_clear(uint sda, uint scl) {
    // Release both lines (gpio_init makes them SIO inputs)
    gpio_init(sda);
    gpio_init(scl);
    gpio_pull_up(sda);
    gpio_pull_up(scl);
    gpio_put(sda, 0);  // the output value is low whenever a pin is set to output
    gpio_put(scl, 0);
    busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);

    // Up to 9 clock pulses, until the peripheral lets go of SDA
    for (int i = 0; i < 9 && !gpio_get(sda); i++) {
        gpio_set_dir(scl, GPIO_OUT);  // SCL low
        busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
        gpio_set_dir(scl, GPIO_IN);   // SCL high
        busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
    }

    // STOP condition: SDA rises while SCL is high
    gpio_set_dir(scl, GPIO_OUT);  // SCL low
    busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
    gpio_set_dir(sda, GPIO_OUT);  // SDA low
    busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
    gpio_set_dir(scl, GPIO_IN);   // SCL high
    busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
    gpio_set_dir(sda, GPIO_IN);   // SDA high: STOP
    busy_wait_us(I2C_CLEAR_HALF_PERIOD_US);
}

// Does anything acknowledge addr (a write) with data on `sda` and clock on
// `scl`? Open drain by hand: a line is released (input; the breakout's pull-up
// takes it high) or driven low. 100 kHz.
static bool i2c_bitbang_probe(uint sda, uint scl, uint8_t addr)
{
    const int d = I2C_CLEAR_HALF_PERIOD_US ;
    gpio_init(sda) ; gpio_init(scl) ;
    gpio_disable_pulls(sda) ; gpio_disable_pulls(scl) ;
    gpio_put(sda, 0) ; gpio_put(scl, 0) ;   // output value low; direction does the rest
    busy_wait_us(d) ;
    gpio_set_dir(sda, GPIO_OUT) ; busy_wait_us(d) ;   // START: SDA falls with SCL high
    gpio_set_dir(scl, GPIO_OUT) ; busy_wait_us(d) ;
    uint8_t byte = (uint8_t)(addr << 1) ;            // write
    for (int i = 7 ; i >= 0 ; i--) {
        gpio_set_dir(sda, (byte >> i) & 1 ? GPIO_IN : GPIO_OUT) ; busy_wait_us(d) ;
        gpio_set_dir(scl, GPIO_IN) ; busy_wait_us(d) ;
        gpio_set_dir(scl, GPIO_OUT) ; busy_wait_us(d) ;
    }
    gpio_set_dir(sda, GPIO_IN) ; busy_wait_us(d) ;   // the ACK bit: the target pulls SDA low
    gpio_set_dir(scl, GPIO_IN) ; busy_wait_us(d) ;
    bool ack = !gpio_get(sda) ;
    gpio_set_dir(scl, GPIO_OUT) ; busy_wait_us(d) ;
    gpio_set_dir(sda, GPIO_OUT) ; busy_wait_us(d) ;  // STOP: SDA rises with SCL high
    gpio_set_dir(scl, GPIO_IN) ; busy_wait_us(d) ;
    gpio_set_dir(sda, GPIO_IN) ; busy_wait_us(d) ;
    return ack ;
}

// mpu6050_reset()/read_raw() ignore I2C errors, so ask the chip who it is:
// a real MPU6050 answers WHO_AM_I (0x75) with 0x68 (clones vary, so any reply
// counts). Returns the ID, or -1 if nothing answered.
static int imu_read_who_am_i(void)
{
    uint8_t reg = 0x75, id = 0 ;
    if (i2c_write_timeout_us(I2C_CHAN, ADDRESS, &reg, 1, true, 10000) != 1) return -1 ;
    if (i2c_read_timeout_us(I2C_CHAN, ADDRESS, &id, 1, false, 10000) != 1) return -1 ;
    return id ;
}
// ################### END AI-GENERATED CODE ###################

// Set up I2C and the MPU6050, with the IMU already powered. Sets imu_ready.
static void imu_init(void)
{
    // ################## BEGIN AI-GENERATED CODE ##################
    imu_found_n = -1 ;

    // Free the bus in case the IMU was left mid-transfer by the last reset
    i2c_bus_clear(SDA_PIN, SCL_PIN) ;
    // ################### END AI-GENERATED CODE ###################

    ////////////////////////////////////////////////////////////////////////
    ///////////////////////// I2C CONFIGURATION ////////////////////////////
    i2c_init(I2C_CHAN, I2C_BAUD_RATE) ;
    gpio_set_function(SDA_PIN, GPIO_FUNC_I2C) ;
    gpio_set_function(SCL_PIN, GPIO_FUNC_I2C) ;
    // ################## BEGIN AI-GENERATED CODE ##################
    // Weak internal pull-ups, so the bus idles high even if the IMU breakout
    // (which normally has its own pull-ups) is missing or disconnected
    gpio_pull_up(SDA_PIN) ;
    gpio_pull_up(SCL_PIN) ;

    // Only set up an MPU6050 that answers (Patrick's order: check first)
    imu_who_am_i = imu_read_who_am_i() ;
    imu_ready = (imu_who_am_i >= 0) ;
    if (!imu_ready) {
        // Is anything on the bus? (an MPU6050 with AD0 high answers at 0x69)
        int n = 0 ;
        for (uint8_t addr = 0x08 ; addr < 0x78 ; addr++) {
            uint8_t b ;
            if (i2c_read_timeout_us(I2C_CHAN, addr, &b, 1, false, 2000) == 1 && n < IMU_SCAN_MAX)
                imu_found[n++] = addr ;
        }
        imu_found_n = n ;

        // Are the lines wired to a powered breakout, and does GP10 power it?
        imu_pwr_level = gpio_get(IMU_PWR_PIN) ;   // the pin's real level, not what we drive
        gpio_init(SDA_PIN) ;
        gpio_init(SCL_PIN) ;
        gpio_pull_down(SDA_PIN) ;
        gpio_pull_down(SCL_PIN) ;
        sleep_ms(2) ;
        imu_sda_up = gpio_get(SDA_PIN) ;
        imu_scl_up = gpio_get(SCL_PIN) ;
        gpio_put(IMU_PWR_PIN, 0) ;
        sleep_ms(50) ;
        imu_sda_off = gpio_get(SDA_PIN) ;
        imu_scl_off = gpio_get(SCL_PIN) ;
        gpio_put(IMU_PWR_PIN, 1) ;
        sleep_ms(IMU_POWER_UP_MS) ;

        // Ask for the MPU6050 by hand, as wired and with SDA/SCL swapped
        imu_bb_normal = i2c_bitbang_probe(SDA_PIN, SCL_PIN, 0x68) | i2c_bitbang_probe(SDA_PIN, SCL_PIN, 0x69) << 1 ;
        imu_bb_swapped = i2c_bitbang_probe(SCL_PIN, SDA_PIN, 0x68) | i2c_bitbang_probe(SCL_PIN, SDA_PIN, 0x69) << 1 ;

        // Back to I2C, so the serve button's power cycle starts from the usual state
        gpio_set_function(SDA_PIN, GPIO_FUNC_I2C) ;
        gpio_set_function(SCL_PIN, GPIO_FUNC_I2C) ;
        gpio_pull_up(SDA_PIN) ;
        gpio_pull_up(SCL_PIN) ;
        return ;
    }
    // ################### END AI-GENERATED CODE ###################

    // MPU6050 initialization
    mpu6050_reset();
    mpu6050_read_raw(acceleration, gyro);
}

// Start the 1 kHz IMU interrupt on the calling core (core 1)
static void imu_irq_start(void)
{
    ////////////////////////////////////////////////////////////////////////
    ///////////////////////// PWM CONFIGURATION ////////////////////////////
    ////////////////////////////////////////////////////////////////////////
    // The PWM is only used as a 1 kHz timer: GPIO 4/5 are not switched to
    // the PWM function, but slice 2 (the one connected to GPIO 5) still wraps.
    slice_num = pwm_gpio_to_slice_num(5);

    // Mask our slice's IRQ output into the PWM block's single interrupt line,
    // and register our interrupt handler
    pwm_clear_irq(slice_num);
    pwm_set_irq_enabled(slice_num, true);
    irq_set_exclusive_handler(PWM_IRQ_WRAP, on_pwm_wrap);
    irq_set_enabled(PWM_IRQ_WRAP, true);

    // This section configures the period of the PWM signals
    pwm_set_wrap(slice_num, WRAPVAL) ;
    pwm_set_clkdiv(slice_num, CLKDIV) ;

    // Start the channel
    pwm_set_mask_enabled((1u << slice_num));
    // ################## BEGIN AI-GENERATED CODE ##################
    imu_irq_running = true ;
    // ################### END AI-GENERATED CODE ###################
}

// ################## BEGIN AI-GENERATED CODE ##################
// Patrick's power cycle: stop sampling, switch the IMU off with both I2C
// lines held low (so it can't be powered through them), switch it back on,
// and set it up again. Takes about 0.4 s. Runs on core 1, which owns the
// IMU interrupt.
static void imu_power_cycle(void)
{
    // 1. Stop the 1 kHz IMU interrupt before touching I2C
    if (imu_irq_running) {
        irq_set_enabled(PWM_IRQ_WRAP, false) ;
        pwm_set_enabled(slice_num, false) ;
        pwm_clear_irq(slice_num) ;
        imu_irq_running = false ;
    }
    imu_ready = false ;

    // 2. Shut down the I2C peripheral and take the pins back as GPIO
    i2c_deinit(I2C_CHAN) ;
    gpio_init(SDA_PIN) ;
    gpio_init(SCL_PIN) ;

    // 3. Power off, holding both I2C lines low while it's off
    gpio_put(IMU_PWR_PIN, 0) ;
    gpio_set_dir(SDA_PIN, GPIO_OUT) ;
    gpio_put(SDA_PIN, 0) ;
    gpio_set_dir(SCL_PIN, GPIO_OUT) ;
    gpio_put(SCL_PIN, 0) ;
    sleep_ms(200) ;

    // 4. Power back on, then release the lines
    gpio_put(IMU_PWR_PIN, 1) ;
    gpio_set_dir(SDA_PIN, GPIO_IN) ;
    gpio_set_dir(SCL_PIN, GPIO_IN) ;
    sleep_ms(IMU_POWER_UP_MS) ;

    // 5. Set it up again, and sample again if it answered. The swing detector
    // starts over: a swing cut off by the power cycle is dropped.
    swing_state = SWING_IDLE ;
    accel_mag_g = 0 ;
    imu_init() ;
    if (imu_ready) imu_irq_start() ;
    imu_power_cycles++ ;
}
// ################### END AI-GENERATED CODE ###################

// Entry point for core 1: the IMU setup and interrupt run here, so a missing
// or stuck IMU (an I2C call that never returns) can't stop core 0 from
// joining WiFi and sending heartbeats
void core1_entry() {
    // ################## BEGIN AI-GENERATED CODE ##################
    // main() switched the IMU's supply on; give it time to start
    sleep_ms(IMU_POWER_UP_MS) ;
    imu_filter_init(&imu_f) ;
    imu_init() ;
    // With no IMU there's nothing to sample. The serve button power-cycles
    // the IMU and tries again.
    if (imu_ready) imu_irq_start() ;

    // Between interrupts, serve the IMU dashboard (web/)
    dash_loop() ;
    // ################### END AI-GENERATED CODE ###################
}

int main() {

    // Overclock
    set_sys_clock_khz(150000, true) ;

    // Initialize stdio
    stdio_init_all();

    // ################## BEGIN AI-GENERATED CODE ##################
    printf("Tennis remote, player %d\n", PLAYER_ID) ;
    // Why this board started: a power-on here, on battery, can be a brownout
    // (the RP2040 reports one as a power-on reset)
    uint32_t chip_reset = vreg_and_chip_reset_hw->chip_reset ;
    if (chip_reset & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_POR_BITS) reset_cause |= TENNIS_RESET_POWER ;
    if (chip_reset & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_RUN_BITS) reset_cause |= TENNIS_RESET_RUN ;
    if (chip_reset & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_PSM_RESTART_BITS) reset_cause |= TENNIS_RESET_DEBUG ;
    if (watchdog_caused_reboot()) reset_cause |= TENNIS_RESET_WATCHDOG ;
    printf("Reset cause:%s%s%s%s\n", reset_cause & TENNIS_RESET_POWER ? " power-on/brownout" : "",
           reset_cause & TENNIS_RESET_RUN ? " reset pin" : "", reset_cause & TENNIS_RESET_DEBUG ? " debugger" : "",
           reset_cause & TENNIS_RESET_WATCHDOG ? " watchdog" : "") ;

    // Debug/IO pins
    gpio_init(ISR_GPIO) ;
    gpio_set_dir(ISR_GPIO, GPIO_OUT) ;
    gpio_put(ISR_GPIO, 0) ;
    gpio_init(HAPTIC_PIN) ;
    gpio_set_dir(HAPTIC_PIN, GPIO_OUT) ;
    gpio_put(HAPTIC_PIN, 0) ;
    gpio_init(SERVE_BUTTON_PIN) ;
    gpio_set_dir(SERVE_BUTTON_PIN, GPIO_IN) ;
    gpio_pull_up(SERVE_BUTTON_PIN) ;
    // The IMU's supply; core 1 waits for it to start before setting it up
    gpio_init(IMU_PWR_PIN) ;
    gpio_set_dir(IMU_PWR_PIN, GPIO_OUT) ;
    gpio_set_drive_strength(IMU_PWR_PIN, GPIO_DRIVE_STRENGTH_12MA) ;
    gpio_put(IMU_PWR_PIN, 1) ;

    queue_init(&swing_queue, sizeof(tennis_pkt_t), 8) ;
    // 128 entries = 256 ms of samples at 500 Hz, to ride out USB hiccups
    queue_init(&dash_queue, sizeof(dash_entry_t), 128) ;
    // ################### END AI-GENERATED CODE ###################

    ////////////////////////////////////////////////////////////////////////
    ///////////////////////////// ROCK AND ROLL ////////////////////////////
    ////////////////////////////////////////////////////////////////////////
    // Bruce Land: with protothreads, give core 0 a moment before starting core 1
    sleep_ms(10) ;
    // start core 1
    // ################## BEGIN AI-GENERATED CODE ##################
    // Core 1 (IMU and dashboard) starts before WiFi, so the dashboard works on
    // a remote plugged into the laptop with no console running
    // ################### END AI-GENERATED CODE ###################
    multicore_reset_core1();
    multicore_launch_core1(core1_entry);

    // Connect to WiFi (retries until the console's access point is up)
    connectWifi(country, WIFI_SSID, WIFI_PASSWORD, auth) ;

    // ################## BEGIN AI-GENERATED CODE ##################
    remote_udp_init() ;

    // Swings detected while WiFi was still joining are stale by now
    tennis_pkt_t stale ;
    while (queue_try_remove(&swing_queue, &stale)) ;
    // ################### END AI-GENERATED CODE ###################

    // start core 0
    // ################## BEGIN AI-GENERATED CODE ##################
    pt_add_thread(protothread_send) ;
    pt_add_thread(protothread_button) ;
    pt_add_thread(protothread_print) ;
    // ################### END AI-GENERATED CODE ###################
    pt_schedule_start ;

}
