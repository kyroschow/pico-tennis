/**
 * ECE 5730 Final Project: tennis remote (one per player, Pico W).
 * Based on Hunter Adams' MPU6050 IMU demo (vha3@cornell.edu) and his
 * Bluetooth GATT server demo.
 *
 * A Bluetooth LE peripheral that the console connects to. Samples the IMU at
 * 1 kHz, runs a Mahony filter for orientation, detects swings from the total
 * acceleration, and notifies the console of each swing, serve-button press
 * and pose, plus a status once a second. The serve button also power-cycles
 * the IMU, which recovers one that has stopped answering.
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
 *  - Core 0: CYW43 + BTstack (background IRQ), protothreads for the link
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

On 2026-12-04 Claude Code replaced WiFi/UDP with Bluetooth LE: the remote is
a GATT server (common/tennis.gatt) whose packets go out as notifications,
following Hunter Adams' GATT server demo. The WiFi/UDP demo's receive callback
and send pattern are gone; the haptic packet now arrives as a GATT write.

The complementary filter follows the form used in Lab 3.
*/

// Include standard libraries
#include <stdio.h>
#include <string.h>
#include <math.h>
// Include PICO libraries
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/flash.h"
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
// ################## BEGIN AI-GENERATED CODE ##################
// Bluetooth LE (BTstack, through the CYW43 driver)
#include "pico/cyw43_arch.h"
#include "btstack.h"
#include "tennis_ble.h"
// ################### END AI-GENERATED CODE ###################
// Include custom libraries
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
// The swing goes to the console as soon as its peak is over: when |a| has
// fallen below this fraction of the highest |a| so far (or the swing ends),
// not when the swing ends. That's a few tens of ms after the peak instead of
// up to SWING_MAX_MS, so the game sees it sooner and the ball barely jumps.
#define PEAK_OVER_FRAC    0.75f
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

// ################## BEGIN AI-GENERATED CODE ##################
// For the status line: packets handed to BTstack, and ones it refused
static uint32_t packets_sent = 0, packets_failed = 0 ;
static int last_send_err = 0 ;             // BTstack error of the last refused notification
static uint16_t reset_cause = 0 ;          // TENNIS_RESET_* bits, read at boot
static volatile uint32_t isr_us_last = 0 ; // longest IMU ISR in the last full second, us

// Timestamped event line: [ms since boot] P<n> ...
#define LOG(fmt, ...) printf("[%7lu] P%d " fmt "\n", (unsigned long)to_ms_since_boot(get_absolute_time()), \
                             PLAYER_ID, ##__VA_ARGS__)
// ################### END AI-GENERATED CODE ###################
static uint8_t tx_seq = 0 ;

// ==================================================
// Swing detector state, only touched by the ISR
// SWING_SENT: the peak is over and the swing has gone to core 0; waiting for
// |a| to settle before the cooldown
enum { SWING_IDLE, SWING_ACTIVE, SWING_SENT, SWING_COOLDOWN } ;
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
        bool ended = accel_mag < ACCEL_END_G || (now_ms - swing_start_ms) > SWING_MAX_MS ;
        if (ended || accel_mag < swing_peak_g * PEAK_OVER_FRAC) {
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
            if (ended) {
                swing_state = SWING_COOLDOWN ;
                swing_cooldown_until = now_ms + SWING_COOLDOWN_MS ;
            } else {
                swing_state = SWING_SENT ;
            }
        }
        break ;
    case SWING_SENT:
        // Already reported: the rest of the swing (follow-through) is ignored
        if (accel_mag < ACCEL_END_G || (now_ms - swing_start_ms) > SWING_MAX_MS) {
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
        if (swing_state == SWING_ACTIVE || swing_state == SWING_SENT) flags |= POSE_SWING_ACTIVE ;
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

// Bluetooth LE peripheral. BTstack runs in the CYW43 driver's background
// interrupt on core 0; the protothreads (also core 0) take its lock before
// touching anything below or calling BTstack.
static const char *ble_name = PLAYER_ID == 1 ? TENNIS_BLE_NAME_P1 : TENNIS_BLE_NAME_P2 ;
static hci_con_handle_t ble_con = HCI_CON_HANDLE_INVALID ;  // the console, when connected
static volatile bool ble_connected = false ;   // a console is connected
static volatile bool ble_notify_on = false ;   // ... and has turned TX notifications on
static volatile uint16_t ble_interval = 0 ;    // the connection interval, 1.25 ms units
static btstack_packet_callback_registration_t hci_callback ;

// Outgoing packets, waiting for BTstack to say it can send (ATT_EVENT_CAN_SEND_NOW).
// Swings, presses and the status go in order; a pose waiting to go out is
// replaced by a newer one, so poses never hold up a swing.
#define TX_QUEUE_SIZE 8
static tennis_pkt_t tx_queue[TX_QUEUE_SIZE] ;
static int tx_head = 0, tx_tail = 0 ;
static tennis_pkt_t tx_pose ;
static bool tx_pose_waiting = false ;
static bool tx_requested = false ;              // a can-send-now event is on its way
static volatile uint32_t tx_dropped = 0 ;       // packets dropped: queue full, or not connected

static void ble_lock(void) { async_context_acquire_lock_blocking(cyw43_arch_async_context()) ; }
static void ble_unlock(void) { async_context_release_lock(cyw43_arch_async_context()) ; }

// With the lock held: ask BTstack for a chance to send, if there's anything to send
static void tx_kick(void)
{
    if (tx_requested || !ble_notify_on) return ;
    if (tx_head == tx_tail && !tx_pose_waiting) return ;
    tx_requested = true ;
    att_server_request_can_send_now_event(ble_con) ;
}

// Queue a swing, press or status for the console (from a protothread)
static void send_event(const tennis_pkt_t *pkt)
{
    ble_lock() ;
    int next = (tx_head + 1) % TX_QUEUE_SIZE ;
    if (!ble_notify_on || next == tx_tail) {
        tx_dropped++ ;
    } else {
        tx_queue[tx_head] = *pkt ;
        tx_head = next ;
        tx_kick() ;
    }
    ble_unlock() ;
}

// Hand the console the newest pose (from a protothread)
static void send_pose(const tennis_pkt_t *pkt)
{
    ble_lock() ;
    if (ble_notify_on) {
        tx_pose = *pkt ;
        tx_pose_waiting = true ;
        tx_kick() ;
    }
    ble_unlock() ;
}

static void tx_clear(void)
{
    tx_head = tx_tail = 0 ;
    tx_pose_waiting = false ;
    tx_requested = false ;
}

// BTstack can send: one notification, then ask again if more is waiting
static void tx_can_send_now(void)
{
    tx_requested = false ;
    if (!ble_notify_on) return ;
    tennis_pkt_t out ;
    if (tx_head != tx_tail) {
        out = tx_queue[tx_tail] ;
        tx_tail = (tx_tail + 1) % TX_QUEUE_SIZE ;
    } else if (tx_pose_waiting) {
        out = tx_pose ;
        tx_pose_waiting = false ;
    } else {
        return ;
    }
    // The header goes on as it's sent, so seq counts packets actually sent
    // (a replaced pose doesn't leave a gap)
    out.magic = TENNIS_MAGIC ;
    out.player = PLAYER_ID ;
    out.seq = tx_seq++ ;
    if (out.type == PKT_SWING)
        SWING_AGE_MS(&out) = (int16_t)(to_ms_since_boot(get_absolute_time()) - out.remote_ms) ;
    uint8_t err = att_server_notify(ble_con, TENNIS_TX_VALUE_HANDLE, (const uint8_t *)&out, sizeof(out)) ;
    if (err == ERROR_CODE_SUCCESS) packets_sent++ ;
    else { packets_failed++ ; last_send_err = err ; }
    tx_kick() ;
}

// The console reads TX: nothing to read (it's for notifications)
static uint16_t att_read_callback(hci_con_handle_t con, uint16_t handle, uint16_t offset,
                                  uint8_t *buffer, uint16_t buffer_size)
{
    (void)con ; (void)handle ; (void)offset ; (void)buffer ; (void)buffer_size ;
    return 0 ;
}

// The console writes: TX's notification switch, or a packet on RX (a haptic buzz)
static int att_write_callback(hci_con_handle_t con, uint16_t handle, uint16_t mode, uint16_t offset,
                              uint8_t *buffer, uint16_t buffer_size)
{
    (void)mode ; (void)offset ;
    if (handle == TENNIS_TX_CCCD_HANDLE && buffer_size >= 2) {
        ble_notify_on = (little_endian_read_16(buffer, 0) & GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION) != 0 ;
        LOG("BLE: console turned notifications %s", ble_notify_on ? "ON: sending" : "off") ;
        if (ble_notify_on) { ble_con = con ; tx_kick() ; }
        else tx_clear() ;
    } else if (handle == TENNIS_RX_VALUE_HANDLE && buffer_size == sizeof(tennis_pkt_t)) {
        tennis_pkt_t pkt ;
        memcpy(&pkt, buffer, sizeof(pkt)) ;
        if (pkt.magic == TENNIS_MAGIC && pkt.type == PKT_HAPTIC) {
            gpio_put(HAPTIC_PIN, 1) ;
            add_alarm_in_ms(pkt.duration_ms, haptic_off, NULL, true) ;
        }
    }
    return 0 ;
}

static const char *disconnect_reason(uint8_t reason)
{
    switch (reason) {
    case ERROR_CODE_CONNECTION_TIMEOUT: return "supervision timeout: lost the other side" ;
    case ERROR_CODE_REMOTE_USER_TERMINATED_CONNECTION: return "the other side hung up" ;
    case ERROR_CODE_CONNECTION_TERMINATED_BY_LOCAL_HOST: return "this side hung up" ;
    case ERROR_CODE_CONNECTION_FAILED_TO_BE_ESTABLISHED: return "never established" ;
    default: return "other" ;
    }
}

// Connection events (HCI) and the ATT server's events
static void ble_packet_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel ; (void)size ;
    if (packet_type != HCI_EVENT_PACKET) return ;
    switch (hci_event_packet_get_type(packet)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
            bd_addr_t addr ;
            gap_local_bd_addr(addr) ;
            LOG("BLE: on, advertising as '%s' (%s)", ble_name, bd_addr_to_str(addr)) ;
        }
        break ;
    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) == GAP_SUBEVENT_LE_CONNECTION_COMPLETE) {
            uint8_t status = gap_subevent_le_connection_complete_get_status(packet) ;
            if (status != ERROR_CODE_SUCCESS) {
                LOG("BLE: connection failed, status 0x%02x", status) ;
                break ;
            }
            bd_addr_t peer ;
            gap_subevent_le_connection_complete_get_peer_address(packet, peer) ;
            ble_con = gap_subevent_le_connection_complete_get_connection_handle(packet) ;
            ble_interval = gap_subevent_le_connection_complete_get_conn_interval(packet) ;
            ble_connected = true ;
            LOG("BLE: CONNECTED to %s (handle 0x%04x): interval %u.%02u ms, latency %u, timeout %u ms",
                bd_addr_to_str(peer), ble_con, ble_interval * 125 / 100, 25 * (ble_interval & 3),
                gap_subevent_le_connection_complete_get_conn_latency(packet),
                gap_subevent_le_connection_complete_get_supervision_timeout(packet) * 10) ;
        }
        break ;
    case HCI_EVENT_LE_META:
        if (hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_UPDATE_COMPLETE) {
            ble_interval = hci_subevent_le_connection_update_complete_get_conn_interval(packet) ;
            LOG("BLE: connection updated: interval %u.%02u ms, latency %u, timeout %u ms",
                ble_interval * 125 / 100, 25 * (ble_interval & 3),
                hci_subevent_le_connection_update_complete_get_conn_latency(packet),
                hci_subevent_le_connection_update_complete_get_supervision_timeout(packet) * 10) ;
        }
        break ;
    case HCI_EVENT_DISCONNECTION_COMPLETE: {
        uint8_t reason = hci_event_disconnection_complete_get_reason(packet) ;
        LOG("BLE: DISCONNECTED, reason 0x%02x (%s); advertising again", reason, disconnect_reason(reason)) ;
        ble_con = HCI_CON_HANDLE_INVALID ;
        ble_connected = false ;
        ble_notify_on = false ;
        ble_interval = 0 ;
        tx_clear() ;
        break ;
    }
    case ATT_EVENT_CAN_SEND_NOW:
        tx_can_send_now() ;
        break ;
    default:
        break ;
    }
}

// Start BTstack: the GATT server, and advertising until the console connects
// (BTstack advertises again by itself after a disconnect)
static void ble_init(void)
{
    l2cap_init() ;
    sm_init() ;
    att_server_init(profile_data, att_read_callback, att_write_callback) ;
    hci_callback.callback = &ble_packet_handler ;
    hci_add_event_handler(&hci_callback) ;
    att_server_register_packet_handler(ble_packet_handler) ;

    // Advertising data: flags, and the name the console looks for
    static uint8_t adv_data[31] ;
    int name_len = strlen(ble_name) ;
    int n = 0 ;
    adv_data[n++] = 2 ;
    adv_data[n++] = BLUETOOTH_DATA_TYPE_FLAGS ;
    adv_data[n++] = 0x06 ;   // general discoverable, no BR/EDR
    adv_data[n++] = name_len + 1 ;
    adv_data[n++] = BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME ;
    memcpy(&adv_data[n], ble_name, name_len) ;
    n += name_len ;
    bd_addr_t null_addr = { 0 } ;
    // Connectable undirected advertising (ADV_IND) on all three channels
    gap_advertisements_set_params(TENNIS_ADV_INTERVAL, TENNIS_ADV_INTERVAL, 0, 0, null_addr, 0x07, 0x00) ;
    gap_advertisements_set_data(n, adv_data) ;
    gap_advertisements_enable(1) ;

    hci_power_control(HCI_POWER_ON) ;
}

// The onboard LED: blinks while waiting for the console, on while connected
// and sending
static PT_THREAD (protothread_led(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static bool on = false ;
    while (1) {
        PT_YIELD_usec(250000) ;
        bool want = ble_notify_on ? true : !on ;
        if (want != on) {
            on = want ;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on) ;
        }
    }
    PT_END(pt) ;
}

// Queues swings as soon as core 1 detects them, button presses, each new
// pose, and the once-a-second status, for BTstack to send. No resends: the
// BLE link layer retries until a packet gets through.
static PT_THREAD (protothread_send(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static uint32_t next_status_ms = 0 ;
    static tennis_pkt_t pkt, event ;
    static uint32_t pose_seq_sent = 0 ;
    static bool bias_announced = false ;

    while (1) {
        PT_YIELD_UNTIL(pt, !queue_is_empty(&swing_queue) || button_event || pose_seq != pose_seq_sent ||
                           to_ms_since_boot(get_absolute_time()) >= next_status_ms) ;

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
            send_pose(&pkt) ;
            // The first still second measures the gyro bias: the racket shows
            // the remote's real direction from here on. Buzz to say so.
            if ((snap.flags & POSE_BIAS_VALID) && !bias_announced) {
                bias_announced = true ;
                LOG("gyro bias measured: racket tracking ready") ;
                gpio_put(HAPTIC_PIN, 1) ;
                add_alarm_in_ms(150, haptic_off, NULL, true) ;
            }
        }

        if (queue_try_remove(&swing_queue, &event)) {
            LOG("SWING %d dps (peak %u mg), gyro X %d dps, %u ms%s", event.peak_dps, event.peak_mg,
                event.aim_dps, event.duration_ms, ble_notify_on ? "" : " -- no console connected, not sent") ;
            send_event(&event) ;
        } else if (button_event) {
            button_event = false ;
            memset(&event, 0, sizeof(event)) ;
            event.type = PKT_BUTTON ;
            event.remote_ms = to_ms_since_boot(get_absolute_time()) ;
            LOG("serve button%s", ble_notify_on ? "" : " -- no console connected, not sent") ;
            send_event(&event) ;
        }

        uint32_t now = to_ms_since_boot(get_absolute_time()) ;
        if (now >= next_status_ms) {
            next_status_ms = now + STATUS_MS ;
            memset(&pkt, 0, sizeof(pkt)) ;
            pkt.type = PKT_STATUS ;
            pkt.remote_ms = now ;
            STATUS_RESET(&pkt) = reset_cause ;
            STATUS_WHO_AM_I(&pkt) = (int16_t)(imu_ready ? imu_who_am_i : -1) ;
            STATUS_ISR_US(&pkt) = (int16_t)(isr_us_last > 32767 ? 32767 : isr_us_last) ;
            STATUS_TX_DROPPED(&pkt) = (uint16_t)tx_dropped ;
            if (ble_notify_on) send_event(&pkt) ;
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
    static uint32_t fails_reported = 0, dropped_reported = 0 ;
    while (1) {
        PT_YIELD_usec(100000) ;
        // Refused sends and dropped packets, summed up once a second
        if (n % 10 == 0 && packets_failed != fails_reported) {
            LOG("%lu notifications refused by BTstack in the last second (last error 0x%02x)",
                (unsigned long)(packets_failed - fails_reported), last_send_err) ;
            fails_reported = packets_failed ;
        }
        if (n % 10 == 0 && tx_dropped != dropped_reported) {
            LOG("%lu packets dropped in the last second (send queue full, or no console connected)",
                (unsigned long)(tx_dropped - dropped_reported)) ;
            dropped_reported = tx_dropped ;
        }
        // Report each IMU power cycle once it's done
        if (imu_power_cycles != cycles_seen) {
            cycles_seen = imu_power_cycles ;
            printf("P%d IMU power-cycled: %s (WHO_AM_I %d)\n", PLAYER_ID,
                   imu_ready ? "ready" : "NOT RESPONDING", imu_who_am_i) ;
        }
        // Once a second, the link and IMU state (also the first thing to
        // check when the console doesn't see this remote)
        if (n++ % 10 == 0) {
            uint16_t iv = ble_interval ;
            printf("[%7lu] P%d BLE %s, interval %u.%02u ms, sent %lu (refused %lu, dropped %lu), "
                   "IMU ISR max %lu us, IMU %s (WHO_AM_I %d)\n",
                   (unsigned long)to_ms_since_boot(get_absolute_time()), PLAYER_ID,
                   ble_notify_on ? "connected, sending" : ble_connected ? "connected, notifications off" :
                   "advertising (no console)",
                   iv * 125 / 100, 25 * (iv & 3),
                   (unsigned long)packets_sent, (unsigned long)packets_failed, (unsigned long)tx_dropped,
                   (unsigned long)isr_us_max,
                   imu_ready ? "ready" : "NOT RESPONDING (check SDA GP8 / SCL GP9 / VCC GP10 / GND; serve button retries)",
                   imu_who_am_i) ;
            isr_us_last = isr_us_max ;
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
// starting Bluetooth and talking to the console
void core1_entry() {
    // ################## BEGIN AI-GENERATED CODE ##################
    // Let core 0 pause this core while it writes flash: BTstack stores its
    // keys there, and an unpaused core 1 fails an assert that stops core 0
    flash_safe_execute_core_init() ;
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
    // Core 1 (IMU and dashboard) starts before Bluetooth, so the dashboard
    // works on a remote plugged into the laptop with no console running
    // ################### END AI-GENERATED CODE ###################
    multicore_reset_core1();
    multicore_launch_core1(core1_entry);

    // ################## BEGIN AI-GENERATED CODE ##################
    // Bluetooth LE: advertise until the console connects. The protothreads
    // run meanwhile; swings and presses are dropped until it does.
    if (cyw43_arch_init()) {
        printf("CYW43 (radio) init failed\n") ;
        return 1 ;
    }
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;
    ble_init() ;
    // ################### END AI-GENERATED CODE ###################

    // start core 0
    // ################## BEGIN AI-GENERATED CODE ##################
    pt_add_thread(protothread_send) ;
    pt_add_thread(protothread_led) ;
    pt_add_thread(protothread_button) ;
    pt_add_thread(protothread_print) ;
    // ################### END AI-GENERATED CODE ###################
    pt_schedule_start ;

}
