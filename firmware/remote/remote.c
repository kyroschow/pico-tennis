/**
 * ECE 5730 Final Project: tennis remote (one per player, Pico W).
 * Based on Hunter Adams' MPU6050 IMU demo (vha3@cornell.edu) and the
 * WiFi/UDP demo (Andrew McDonnell, Bruce Land).
 *
 * Joins the console's access point, samples the IMU at 1 kHz, runs a
 * complementary filter for orientation, detects swings, and sends a small
 * UDP packet to the console for each swing, serve-button press and heartbeat.
 * Build tennis_remote_p1 or tennis_remote_p2; the only difference is PLAYER_ID.
 *
 * HARDWARE CONNECTIONS
 *  - GPIO 8  ---> MPU6050 SDA
 *  - GPIO 9  ---> MPU6050 SCL
 *  - 3.3v    ---> MPU6050 VCC
 *  - GND     ---> MPU6050 GND
 *  - GPIO 15 ---> serve button ---> GND (internal pull-up)
 *  - GPIO 14 ---> haptic motor driver (transistor base/gate), active high
 *  - GPIO 2  ---> IMU ISR timing, for the oscilloscope
 *  - GPIO 0/1 --> UART0 TX/RX, 115200 baud, debug printout
 *
 * RESOURCES USED
 *  - Core 0: CYW43 + lwIP (background IRQ), protothreads for networking
 *  - Core 1: PWM slice 2 wrap interrupt at 1 kHz for the IMU (no PWM pins used);
 *    between interrupts, the IMU dashboard stream over USB (web/imu.html)
 *  - I2C0 at 400 kHz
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

The complementary filter follows the form used in Lab 3; swing detection is
a placeholder threshold detector, meant to be tuned or replaced in week 1.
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
// LWIP libraries
#include "lwip/pbuf.h"
#include "lwip/udp.h"
// Include custom libraries
#include "connect.h"
#include "mpu6050.h"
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

// IMU sample period, set by the PWM wrap below (150 MHz / 25 / 6000 = 1 kHz)
#define IMU_DT 0.001f

// Which gyro axis the racket rotates about in a forehand/backhand, and its
// sign. Depends on how the board sits in the handle: watch the serial
// printout while swinging and pick the axis with the big spikes.
#define SWING_AXIS 2
#define SWING_SIGN 1

// Swing detector thresholds (deg/s on SWING_AXIS). A swing starts when the
// rate crosses SWING_START_DPS and ends when it falls back below SWING_END_DPS.
#define SWING_START_DPS   300.0f
#define SWING_END_DPS     150.0f
#define SWING_COOLDOWN_MS 300

// Complementary filter weight on the gyro (Lab 3 used 0.999 at 1 kHz)
#define GYRO_WEIGHT 0.999f

// IMU dashboard (web/imu.html): low-passed accel and gyro streamed over USB.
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
// Orientation from the complementary filter, degrees. Written by the core 1
// ISR, read by core 0 (a 32-bit float store/load can't tear).
volatile float pitch_deg = 0, roll_deg = 0 ;
// Latest swing-axis rate, deg/s, for the printout
volatile float swing_rate_dps = 0 ;
// Set by core 1 once the MPU6050 has answered its init writes; stays false if
// the I2C bus is stuck, which the status line reports
volatile bool imu_ready = false ;
// WHO_AM_I value the MPU6050 returned at init, or -1 if the I2C transfer failed
volatile int imu_who_am_i = -1 ;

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
                         // swing: v[0] = peak deg/s, v[1] = duration ms (plain ints)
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
// ################### END AI-GENERATED CODE ###################
static uint8_t tx_seq = 0 ;

// ==================================================
// Swing detector state, only touched by the ISR
enum { SWING_IDLE, SWING_ACTIVE, SWING_COOLDOWN } ;
static int swing_state = SWING_IDLE ;
static float swing_peak ;
static uint32_t swing_start_ms, swing_peak_ms, swing_cooldown_until ;

static void detect_swing(float rate, uint32_t now_ms)
{
    float mag = fabsf(rate) ;
    switch (swing_state) {
    case SWING_IDLE:
        if (mag > SWING_START_DPS) {
            swing_state = SWING_ACTIVE ;
            swing_peak = rate ;
            swing_start_ms = swing_peak_ms = now_ms ;
        }
        break ;
    case SWING_ACTIVE:
        if (mag > fabsf(swing_peak)) {
            swing_peak = rate ;
            swing_peak_ms = now_ms ;
        }
        if (mag < SWING_END_DPS) {
            // Swing finished: hand it to core 0. The timestamp is the moment of
            // peak racket speed, which is the best guess at the contact time.
            tennis_pkt_t pkt = {
                .type = PKT_SWING,
                .remote_ms = swing_peak_ms,
                .peak_dps = (int16_t)swing_peak,
                .duration_ms = (uint16_t)(now_ms - swing_start_ms),
                .pitch_cdeg = (int16_t)(pitch_deg * 100),
                .roll_cdeg = (int16_t)(roll_deg * 100),
            } ;
            queue_try_add(&swing_queue, &pkt) ;
            // Mark the swing on the dashboard, at the sample of peak rate
            if (dash_streaming) {
                dash_entry_t mark = { .kind = DASH_SWING, .tick = imu_tick - (now_ms - swing_peak_ms) } ;
                mark.v[0] = (fix15)swing_peak ;
                mark.v[1] = (fix15)(now_ms - swing_start_ms) ;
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

// Interrupt service routine
void on_pwm_wrap() {

    // Clear the interrupt flag that brought us here
    pwm_clear_irq(pwm_gpio_to_slice_num(5));
    gpio_put(ISR_GPIO, 1) ;

    // Read the IMU
    // NOTE! This is in 15.16 fixed point. Accel in g's, gyro in deg/s
    // If you want these values in floating point, call fix2float15() on
    // the raw measurements.
    mpu6050_read_raw(acceleration, gyro);

    // ################## BEGIN AI-GENERATED CODE ##################
    // The RP2040's Cortex-M0+ has no FPU, so these floats (atan2f and sqrtf
    // especially) run in software. Measure this ISR on ISR_GPIO; if it takes
    // more than about half the 1 ms period, move the angle math out of the ISR
    // or to fix15 (PLAN.md, remotes checklist).
    float ax = fix2float15(acceleration[0]) ;
    float ay = fix2float15(acceleration[1]) ;
    float az = fix2float15(acceleration[2]) ;
    float gx = fix2float15(gyro[0]) ;
    float gy = fix2float15(gyro[1]) ;

    // Complementary filter: integrate the gyro, and pull slowly toward the
    // gravity direction from the accelerometer. Check the signs by tilting the
    // board slowly: the gyro and accel terms must move the angle the same way.
    float pitch_accel = atan2f(-ax, sqrtf(ay*ay + az*az)) * (180.0f / (float)M_PI) ;
    float roll_accel  = atan2f(ay, az) * (180.0f / (float)M_PI) ;
    pitch_deg = GYRO_WEIGHT * (pitch_deg + gy * IMU_DT) + (1.0f - GYRO_WEIGHT) * pitch_accel ;
    roll_deg  = GYRO_WEIGHT * (roll_deg  + gx * IMU_DT) + (1.0f - GYRO_WEIGHT) * roll_accel ;

    float rate = SWING_SIGN * fix2float15(gyro[SWING_AXIS]) ;
    swing_rate_dps = rate ;
    detect_swing(rate, to_ms_since_boot(get_absolute_time())) ;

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
static void send_packet(tennis_pkt_t *pkt)
{
    pkt->magic = TENNIS_MAGIC ;
    pkt->player = PLAYER_ID ;
    pkt->seq = tx_seq++ ;

    // lwIP calls from thread context must hold the lwIP lock in threadsafe_background mode
    cyw43_arch_lwip_begin() ;
    struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, sizeof(*pkt), PBUF_RAM) ;
    if (p != NULL) {
        memcpy(p->payload, pkt, sizeof(*pkt)) ;
        err_t er = udp_sendto(remote_pcb, p, &console_addr, TENNIS_UDP_PORT) ;
        pbuf_free(p) ;
        if (er != ERR_OK) printf("Failed to send UDP packet! error=%d\n", er) ;
        // ################## BEGIN AI-GENERATED CODE ##################
        if (er == ERR_OK) packets_sent++ ; else packets_failed++ ;
        // ################### END AI-GENERATED CODE ###################
    } else {
        // ################## BEGIN AI-GENERATED CODE ##################
        packets_failed++ ;
        // ################### END AI-GENERATED CODE ###################
    }
    cyw43_arch_lwip_end() ;
}

// Sends swings as soon as core 1 detects them, button presses, and a heartbeat
static PT_THREAD (protothread_send(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static uint32_t next_heartbeat_ms = 0 ;
    static tennis_pkt_t pkt ;

    while (1) {
        PT_YIELD_UNTIL(pt, !queue_is_empty(&swing_queue) || button_event ||
                           to_ms_since_boot(get_absolute_time()) >= next_heartbeat_ms) ;

        if (queue_try_remove(&swing_queue, &pkt)) {
            send_packet(&pkt) ;
            printf("SWING peak %d dps, %u ms\n", pkt.peak_dps, pkt.duration_ms) ;
        }
        if (button_event) {
            button_event = false ;
            memset(&pkt, 0, sizeof(pkt)) ;
            pkt.type = PKT_BUTTON ;
            pkt.remote_ms = to_ms_since_boot(get_absolute_time()) ;
            send_packet(&pkt) ;
        }
        uint32_t now = to_ms_since_boot(get_absolute_time()) ;
        if (now >= next_heartbeat_ms) {
            next_heartbeat_ms = now + HEARTBEAT_MS ;
            memset(&pkt, 0, sizeof(pkt)) ;
            pkt.type = PKT_HEARTBEAT ;
            pkt.remote_ms = now ;
            pkt.pitch_cdeg = (int16_t)(pitch_deg * 100) ;
            pkt.roll_cdeg = (int16_t)(roll_deg * 100) ;
            send_packet(&pkt) ;
        }
    }
    PT_END(pt) ;
}

// Debounced serve button, polled every 10 ms. Sets button_event on each press.
static PT_THREAD (protothread_button(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static bool was_pressed = false ;
    while (1) {
        PT_YIELD_usec(10000) ;
        bool pressed = !gpio_get(SERVE_BUTTON_PIN) ;
        if (pressed && !was_pressed) button_event = true ;
        was_pressed = pressed ;
    }
    PT_END(pt) ;
}

// Orientation printout at 10 Hz, for the week 1 checkoff
static PT_THREAD (protothread_print(struct pt *pt))
{
    PT_BEGIN(pt) ;
    static int n = 0 ;
    while (1) {
        PT_YIELD_usec(100000) ;
        // Once a second, the WiFi link and IMU state (also the first thing to
        // check when the console doesn't see this remote)
        if (n++ % 10 == 0) {
            int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) ;
            printf("P%d WiFi %s, IP %s, sent %lu packets (%lu failed), IMU %s (WHO_AM_I %d)\n", PLAYER_ID,
                   link == CYW43_LINK_UP ? "up" : link == CYW43_LINK_JOIN ? "joined, no IP" :
                   link == CYW43_LINK_NOIP ? "no IP" : link == CYW43_LINK_BADAUTH ? "bad password" :
                   link == CYW43_LINK_NONET ? "network not found" : "down",
                   ip4addr_ntoa(netif_ip_addr4(netif_default)),
                   (unsigned long)packets_sent, (unsigned long)packets_failed,
                   imu_ready ? "ready" : "NOT RESPONDING (check SDA GP8 / SCL GP9 / 3V3 / GND)",
                   imu_who_am_i) ;
        }
        // The dashboard plots these itself, so don't flood its log
        if (imu_ready && !dash_streaming) {
            printf("P%d pitch %7.1f  roll %7.1f  swing-axis %7.1f dps\n",
                   PLAYER_ID, pitch_deg, roll_deg, swing_rate_dps) ;
        }
    }
    PT_END(pt) ;
}
// ################### END AI-GENERATED CODE ###################

// ################## BEGIN AI-GENERATED CODE ##################
// ==================================================
// === IMU dashboard (core 1)
// ==================================================
// web/imu.html talks to this over the remote's USB serial port. Lines from
// the remote that start with '$' are data; everything else is ordinary
// printf text, which the page shows as a log:
//   $I,<tick>,<ax>,<ay>,<az>,<gx>,<gy>,<gz>   low-passed sample; accel in mg,
//                                             gyro in 0.1 deg/s, tick = 1 ms
//   $S,<tick>,<peak dps>,<duration ms>        the swing detector fired; tick of the peak
//   $C,<player>,<rate Hz>,<lpf shift>,<gyro FS dps>,<accel FS g>,
//      <swing axis>,<swing sign>,<start dps>,<end dps>,<dropped>   settings, every second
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
    return snprintf(buf, size, "$C,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lu\n",
                    PLAYER_ID, DASH_RATE_HZ, dash_lpf_shift, GYRO_FS_DPS, ACCEL_FS_G,
                    SWING_AXIS, SWING_SIGN, (int)SWING_START_DPS, (int)SWING_END_DPS,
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
            used += snprintf(out + used, sizeof(out) - used, "$S,%lu,%d,%d\n",
                             (unsigned long)e.tick, (int)e.v[0], (int)e.v[1]) ;
        }
    }
    dash_write(out, used) ;
}

// Core 1's main loop, between IMU interrupts
static void dash_loop(void)
{
    uint32_t next_config_ms = 0 ;
    while (1) {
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

// Entry point for core 1: the IMU setup and interrupt run here, so a missing
// or stuck IMU (an I2C call that never returns) can't stop core 0 from
// joining WiFi and sending heartbeats
void core1_entry() {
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
    // ################### END AI-GENERATED CODE ###################

    // MPU6050 initialization
    mpu6050_reset();
    mpu6050_read_raw(acceleration, gyro);

    // ################## BEGIN AI-GENERATED CODE ##################
    // mpu6050_reset()/read_raw() ignore I2C errors, so ask the chip who it is:
    // a real MPU6050 answers WHO_AM_I (0x75) with 0x68 (clones vary). A NACK
    // or a stuck bus fails the transfer, and the readings would be garbage.
    uint8_t who_reg = 0x75 ;
    uint8_t who = 0 ;
    int w = i2c_write_timeout_us(I2C_CHAN, ADDRESS, &who_reg, 1, true, 10000) ;
    int r = i2c_read_timeout_us(I2C_CHAN, ADDRESS, &who, 1, false, 10000) ;
    imu_who_am_i = (w == 1 && r == 1) ? who : -1 ;
    imu_ready = (imu_who_am_i >= 0) ;
    // ################### END AI-GENERATED CODE ###################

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
    // Between interrupts, serve the IMU dashboard (web/imu.html)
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
