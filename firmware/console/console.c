/**
 * ECE 5730 Final Project: tennis console (Pico W).
 * Based on the pico-examples access_point demo (Raspberry Pi), which Bruce
 * Land's access_point_server builds on, and the WiFi/UDP demo.
 *
 * The console is a bridge between the two remotes and the web page:
 *  - it runs the WiFi access point (and DHCP server) that both remotes join,
 *  - forwards every UDP packet from a remote to the page over USB serial,
 *  - and relays the page's haptic commands back to the remotes.
 * The page (Web Serial, in Chrome or Edge) runs the game, graphics and sound.
 * Messages to and from the page are defined in web_proto.h.
 *
 * HARDWARE CONNECTIONS
 *  - USB ---> laptop running the web page
 *  - GPIO 0/1 --> UART0 TX/RX, 115200 baud, debug printout
 *
 * RESOURCES USED
 *  - Core 0 only: CYW43 + lwIP (background IRQ), TinyUSB (USB IRQ, polled
 *    from a protothread), protothreads for the remote and page links
 *  - The CYW43 driver's PIO state machine, DMA channels and timer alarm
 */

/*
AI-GENERATED CODE LABELLING

Regions between the BEGIN/END AI-GENERATED CODE banners were written by
Claude Code (Anthropic, Claude Opus 5.5): first on 2026-10-31 while setting
up the project skeleton, then rewritten on 2026-11-12 following PLAN.md,
when the game, VGA drawing and DAC sound moved to the web page and the
console became a WiFi-to-USB bridge.

Code OUTSIDE the banners is the pico-examples access_point demo (access
point and DHCP server setup), moved into this file. dhcpserver/ is copied
unchanged from pico-examples (tag sdk-2.3.0).
*/

// Include standard libraries
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
// Include Pico libraries
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
// LWIP libraries
#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "lwip/ip4_addr.h"
// Access point helpers (pico-examples)
#include "dhcpserver.h"
// Include protothreads
#include "pt_cornell_rp2040_v1_4.h"
// ################## BEGIN AI-GENERATED CODE ##################
#include "tusb.h"
#include "tennis_net.h"
#include "web_proto.h"
#include "cobs.h"

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// ==================================================
// === page link (USB serial, COBS-framed messages)
// ==================================================
static uint32_t page_tx_full = 0;  // sends refused because the USB buffer was full
static uint32_t page_rx_bad = 0;   // received messages that failed COBS, CRC or version checks

// True while a page has the port open (the host asserts DTR)
static bool page_link_up(void)
{
    return tud_cdc_connected();
}

// Frame and send one message: envelope, CRC, COBS, delimiter. Returns false,
// and sends nothing, if no page is listening or the USB buffer can't take the
// whole message right now.
static bool page_send(uint8_t type, const void *payload, size_t len)
{
    static uint8_t env[WEB_MAX_ENVELOPE];
    static uint8_t enc[WEB_MAX_ENVELOPE + 2];
    if (len > WEB_MAX_PAYLOAD || !page_link_up()) return false;

    env[0] = WEB_PROTO_VERSION;
    env[1] = type;
    memcpy(&env[2], payload, len);   // memcpy, not a cast: &env[2] isn't word aligned
    uint16_t crc = crc16_ccitt(env, 2 + len);
    env[2 + len] = crc & 0xFF;
    env[3 + len] = crc >> 8;

    size_t n = cobs_encode(env, len + 4, enc);
    enc[n++] = 0x00;
    if (tud_cdc_write_available() < n) {
        page_tx_full++;
        return false;
    }
    tud_cdc_write(enc, n);
    tud_cdc_write_flush();
    return true;
}

// Debug text for the page, alongside printf on the UART
static void page_log(const char *fmt, ...)
{
    char text[WEB_MAX_LOG_LEN + 1];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (len < 0) return;
    if (len > WEB_MAX_LOG_LEN) len = WEB_MAX_LOG_LEN;
    page_send(MSG_LOG, text, len);
}

// ==================================================
// === remote link (UDP over the access point)
// ==================================================
// Packets are copied out of lwIP in the receive callback, with their arrival
// time, and forwarded by protothread_remote_rx. Single producer (the lwIP
// background IRQ) and single consumer (the thread), both on core 0.
typedef struct {
    tennis_pkt_t pkt;
    uint32_t arrival_ms;
    ip_addr_t addr;
} remote_rx_entry_t;

#define REMOTE_RX_RING_SIZE 16
static remote_rx_entry_t remote_rx_ring[REMOTE_RX_RING_SIZE];
static volatile uint32_t remote_rx_head = 0, remote_rx_tail = 0;

static struct udp_pcb *remote_pcb;

// Where each remote last sent from, so haptic commands can be sent back.
// Index 0 is player 1.
static ip_addr_t remote_addr[2];
static bool remote_seen[2] = { false, false };

// Runs in the lwIP background interrupt: copy and get out
static void remote_udp_recv(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                            const ip_addr_t *addr, u16_t port)
{
    if (p == NULL) return;
    uint32_t next = (remote_rx_head + 1) % REMOTE_RX_RING_SIZE;
    if (p->tot_len == sizeof(tennis_pkt_t) && next != remote_rx_tail) {
        remote_rx_entry_t *e = &remote_rx_ring[remote_rx_head];
        pbuf_copy_partial(p, &e->pkt, sizeof(tennis_pkt_t), 0);
        e->arrival_ms = now_ms();
        ip_addr_copy(e->addr, *addr);
        if (e->pkt.magic == TENNIS_MAGIC && (e->pkt.player == 1 || e->pkt.player == 2)) {
            remote_rx_head = next;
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

// Forward each remote packet to the page as soon as it arrives
static PT_THREAD (protothread_remote_rx(struct pt *pt))
{
    PT_BEGIN(pt);
    while (1) {
        PT_YIELD_UNTIL(pt, remote_rx_tail != remote_rx_head);
        remote_rx_entry_t *e = &remote_rx_ring[remote_rx_tail];

        if (page_link_up()) {
            web_remote_pkt_t msg = { .console_ms = e->arrival_ms, .pkt = e->pkt };
            if (!page_send(MSG_REMOTE_PKT, &msg, sizeof(msg))) {
                // USB buffer full: keep the packet and retry on the next pass
                PT_YIELD(pt);
                continue;
            }
        }
        // With no page listening, packets are only logged and dropped

        int p = e->pkt.player - 1;
        ip_addr_copy(remote_addr[p], e->addr);
        if (!remote_seen[p]) {
            remote_seen[p] = true;
            printf("P%d remote first heard from at %s\n", p + 1, ipaddr_ntoa(&e->addr));
        }
        if (e->pkt.type == PKT_SWING) {
            printf("P%d swing %d dps, %u ms\n", p + 1, e->pkt.peak_dps, e->pkt.duration_ms);
        } else if (e->pkt.type == PKT_BUTTON) {
            printf("P%d serve button\n", p + 1);
        }
        remote_rx_tail = (remote_rx_tail + 1) % REMOTE_RX_RING_SIZE;
    }
    PT_END(pt);
}

// ==================================================
// === page link: receiving
// ==================================================
static void page_handle_message(const uint8_t *enc, size_t len)
{
    static uint8_t env[WEB_MAX_ENVELOPE + 2];
    size_t n = cobs_decode(enc, len, env);
    if (n < 4) { page_rx_bad++; return; }
    uint16_t crc = crc16_ccitt(env, n - 2);
    if ((uint16_t)(env[n - 2] | (env[n - 1] << 8)) != crc || env[0] != WEB_PROTO_VERSION) {
        page_rx_bad++;
        return;
    }
    const uint8_t *payload = &env[2];
    size_t payload_len = n - 4;

    switch (env[1]) {
    case MSG_PING:
        if (payload_len == sizeof(web_ping_t)) {
            web_ping_t ping;
            memcpy(&ping, payload, sizeof(ping));   // copy, not a cast: alignment
            web_pong_t pong = { .browser_ms = ping.browser_ms, .console_ms = now_ms() };
            page_send(MSG_PONG, &pong, sizeof(pong));   // dropped if full; the page pings again
        }
        break;
    case MSG_HAPTIC:
        if (payload_len == sizeof(web_haptic_t)) {
            web_haptic_t cmd;
            memcpy(&cmd, payload, sizeof(cmd));
            if (cmd.player == 1 || cmd.player == 2) remote_send_haptic(cmd.player - 1, cmd.duration_ms);
        }
        break;
    default:
        page_rx_bad++;
        break;
    }
}

// Collect bytes until a 0x00 delimiter ends a message. An overlong message is
// discarded up to the next delimiter.
#define PAGE_RX_BUF_SIZE 256
static uint8_t page_rx_buf[PAGE_RX_BUF_SIZE];
static size_t page_rx_len = 0;
static bool page_rx_overflow = false;

static void page_rx_byte(uint8_t b)
{
    if (b != 0x00) {
        if (page_rx_len < PAGE_RX_BUF_SIZE) page_rx_buf[page_rx_len++] = b;
        else page_rx_overflow = true;
        return;
    }
    if (!page_rx_overflow && page_rx_len > 0) page_handle_message(page_rx_buf, page_rx_len);
    page_rx_len = 0;
    page_rx_overflow = false;
}

// ==================================================
// === access point status
// ==================================================
// Which stations (remotes) have joined the access point. A remote that has
// joined but sends nothing points at the remote's firmware; one that never
// joins points at WiFi (wrong SSID/password, wrong firmware, not powered).
#define AP_MAX_LISTED 4
static bool ap_status_dirty = true;   // report again, e.g. when a page connects

static PT_THREAD (protothread_ap_status(struct pt *pt))
{
    PT_BEGIN(pt);
    static int last_count = -1;
    PT_INTERVAL_INIT();
    while (1) {
        PT_YIELD_INTERVAL(1000000);
        uint8_t macs[AP_MAX_LISTED * 6];
        int count = AP_MAX_LISTED;
        cyw43_arch_lwip_begin();
        cyw43_wifi_ap_get_stas(&cyw43_state, &count, macs);
        cyw43_arch_lwip_end();
        if (count == last_count && !ap_status_dirty) continue;
        last_count = count;
        ap_status_dirty = false;

        char list[AP_MAX_LISTED * 18 + 1] = "";
        int listed = count < AP_MAX_LISTED ? count : AP_MAX_LISTED;
        for (int i = 0; i < listed; i++) {
            const uint8_t *m = &macs[6 * i];
            snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%02x:%02x:%02x:%02x:%02x:%02x",
                     i ? " " : "", m[0], m[1], m[2], m[3], m[4], m[5]);
        }
        printf("%d station(s) on %s %s\n", count, TENNIS_SSID, list);
        page_log("%d station(s) on %s %s", count, TENNIS_SSID, list);
    }
    PT_END(pt);
}

// Runs TinyUSB and reads from the page. All TinyUSB calls stay on core 0 in
// protothreads, which never interrupt each other: TinyUSB isn't thread-safe.
static PT_THREAD (protothread_page_link(struct pt *pt))
{
    PT_BEGIN(pt);
    static bool was_up = false;
    while (1) {
        tud_task();

        bool up = page_link_up();
        if (up && !was_up) {
            printf("page connected\n");
            page_log("Pico Tennis console, protocol v%d", WEB_PROTO_VERSION);
            ap_status_dirty = true;   // tell the new page who has joined the access point
        } else if (!up && was_up) {
            printf("page disconnected (%lu sends refused, %lu bad messages)\n",
                   (unsigned long)page_tx_full, (unsigned long)page_rx_bad);
            page_rx_len = 0;
            page_rx_overflow = false;
        }
        was_up = up;

        while (tud_cdc_available()) {
            uint8_t chunk[64];
            uint32_t n = tud_cdc_read(chunk, sizeof(chunk));
            for (uint32_t i = 0; i < n; i++) page_rx_byte(chunk[i]);
        }
        PT_YIELD(pt);
    }
    PT_END(pt);
}
// ################### END AI-GENERATED CODE ###################

// ========================================
// === main
// ========================================
// USE ONLY C-sdk library
int main(){
  // initialize stio
  stdio_init_all() ;

  // ################## BEGIN AI-GENERATED CODE ##################
  printf("Tennis console\n");
  // ################### END AI-GENERATED CODE ###################

  // ===== WiFi access point (from pico-examples access_point) =====
  if (cyw43_arch_init()) {
      printf("failed to initialise WiFi\n");
      return 1;
  }

  // ################## BEGIN AI-GENERATED CODE ##################
  const char *ap_name = TENNIS_SSID;
  const char *password = TENNIS_PASSWORD;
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
  cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);

  int max_stations = 0;
  cyw43_arch_lwip_begin();
  cyw43_wifi_ap_get_max_stas(&cyw43_state, &max_stations);
  cyw43_arch_lwip_end();
  printf("Access point '%s' up at %s, UDP port %d, up to %d stations\n",
         ap_name, ip4addr_ntoa(&gw), TENNIS_UDP_PORT, max_stations);

  // USB serial to the page (our own descriptors in usb_descriptors.c)
  tusb_init();

  pt_add_thread(protothread_remote_rx);
  pt_add_thread(protothread_page_link);
  pt_add_thread(protothread_ap_status);
  // ################### END AI-GENERATED CODE ###################

  // start scheduler
  pt_schedule_start ;
}
