// Includes
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

// ################## BEGIN AI-GENERATED CODE ##################
#include <string.h>
#include "pico/stdio_usb.h"

// Wifi information: the console's access point, from tennis_net.h
#include "tennis_net.h"
#define WIFI_SSID     TENNIS_SSID
#define WIFI_PASSWORD TENNIS_PASSWORD

// How long to try each connection attempt, and how long to wait at boot for a
// USB serial monitor so the first attempt's printout isn't lost
#define CONNECT_ATTEMPT_MS   15000
#define WAIT_FOR_USB_MS      3000
// ################### END AI-GENERATED CODE ###################
uint32_t country = CYW43_COUNTRY_USA ;
// ################## BEGIN AI-GENERATED CODE ##################
// The console's access point is WPA2-AES (cyw43_arch_enable_ap_mode with
// CYW43_AUTH_WPA2_AES_PSK), so ask for exactly that rather than WPA2/WPA mixed
uint32_t auth = CYW43_AUTH_WPA2_AES_PSK ;

// ---------------------------------------------------------------- diagnostics
static const char *wifi_link_name(int s) {
    // cyw43_wifi_link_status(): the radio's view of the join
    switch (s) {
    case CYW43_LINK_DOWN:    return "down" ;
    case CYW43_LINK_JOIN:    return "joined" ;
    case CYW43_LINK_FAIL:    return "FAILED" ;
    case CYW43_LINK_NONET:   return "NO MATCHING NETWORK" ;
    case CYW43_LINK_BADAUTH: return "BAD PASSWORD / AUTH" ;
    default:                 return "?" ;
    }
}

static const char *tcpip_link_name(int s) {
    // cyw43_tcpip_link_status(): joined, plus whether DHCP gave us an address
    switch (s) {
    case CYW43_LINK_DOWN:    return "down" ;
    case CYW43_LINK_JOIN:    return "joined, waiting for DHCP" ;
    case CYW43_LINK_NOIP:    return "joined, NO IP" ;
    case CYW43_LINK_UP:      return "UP (has IP)" ;
    case CYW43_LINK_FAIL:    return "FAILED" ;
    case CYW43_LINK_NONET:   return "NO MATCHING NETWORK" ;
    case CYW43_LINK_BADAUTH: return "BAD PASSWORD / AUTH" ;
    default:                 return "?" ;
    }
}

static const char *auth_mode_name(uint8_t a) {
    // cyw43_ev_scan_result_t.auth_mode bits: 1 = WEP, 2 = WPA, 4 = WPA2
    if (a == 0) return "open" ;
    if ((a & 4) && (a & 2)) return "WPA/WPA2" ;
    if (a & 4) return "WPA2" ;
    if (a & 2) return "WPA" ;
    if (a & 1) return "WEP" ;
    return "?" ;
}

// Scan results arrive in the WiFi driver's background interrupt, so the
// callback only stores them; scan_and_report() prints after the scan ends.
#define SCAN_MAX 24
typedef struct { uint8_t bssid[6] ; char ssid[33] ; uint16_t channel ; int16_t rssi ; uint8_t auth ; } scan_entry_t ;
static scan_entry_t scan_results[SCAN_MAX] ;
static volatile int scan_count ;

static int scan_cb(void *env, const cyw43_ev_scan_result_t *r) {
    (void)env ;
    if (r == NULL) return 0 ;
    for (int i = 0 ; i < scan_count ; i++) {
        if (memcmp(scan_results[i].bssid, r->bssid, 6) == 0) {   // already listed: keep the best RSSI
            if (r->rssi > scan_results[i].rssi) scan_results[i].rssi = r->rssi ;
            return 0 ;
        }
    }
    if (scan_count >= SCAN_MAX) return 0 ;
    scan_entry_t *e = &scan_results[scan_count] ;
    memcpy(e->bssid, r->bssid, 6) ;
    int n = r->ssid_len < 32 ? r->ssid_len : 32 ;
    memcpy(e->ssid, r->ssid, n) ;
    e->ssid[n] = 0 ;
    e->channel = r->channel ;
    e->rssi = r->rssi ;
    e->auth = r->auth_mode ;
    scan_count++ ;
    return 0 ;
}

// Scan all channels and print what's visible. Returns true if the console's
// SSID was seen.
static bool scan_and_report(const char *ssid) {
    scan_count = 0 ;
    cyw43_wifi_scan_options_t opts = {0} ;
    cyw43_arch_lwip_begin() ;
    int err = cyw43_wifi_scan(&cyw43_state, &opts, NULL, scan_cb) ;
    cyw43_arch_lwip_end() ;
    if (err != 0) {
        printf("  scan failed to start (%d)\n", err) ;
        return false ;
    }
    absolute_time_t until = make_timeout_time_ms(10000) ;
    while (cyw43_wifi_scan_active(&cyw43_state) && !time_reached(until)) sleep_ms(20) ;

    bool found = false ;
    printf("  scan: %d network(s) visible\n", scan_count) ;
    for (int i = 0 ; i < scan_count ; i++) {
        scan_entry_t *e = &scan_results[i] ;
        bool match = strcmp(e->ssid, ssid) == 0 ;
        found |= match ;
        printf("    %-32s ch %2u  rssi %4d dBm  %-8s %02x:%02x:%02x:%02x:%02x:%02x%s\n",
               e->ssid[0] ? e->ssid : "(hidden)", e->channel, e->rssi, auth_mode_name(e->auth),
               e->bssid[0], e->bssid[1], e->bssid[2], e->bssid[3], e->bssid[4], e->bssid[5],
               match ? "   <== console" : "") ;
    }
    if (!found) {
        printf("  '%s' NOT FOUND: is the console powered and running tennis_console?\n"
               "  (the console's LED flashes with each heartbeat it receives)\n", ssid) ;
    }
    return found ;
}

// One connection attempt, printing every state change. Returns 0 once the
// link is up with an IP address.
static int connect_once(const char *ssid, const char *pass, uint32_t auth_mode) {
    uint32_t t0 = to_ms_since_boot(get_absolute_time()) ;
    int err = cyw43_arch_wifi_connect_async(ssid, pass, auth_mode) ;
    if (err != 0) {
        printf("  connect could not start (%d)\n", err) ;
        return err ;
    }
    int last_wifi = 1000, last_tcpip = 1000 ;
    while (1) {
        int wifi = cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA) ;
        int tcpip = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) ;
        uint32_t dt = to_ms_since_boot(get_absolute_time()) - t0 ;
        if (wifi != last_wifi || tcpip != last_tcpip) {
            printf("  %5lu ms  wifi: %-20s  ip: %s\n", (unsigned long)dt, wifi_link_name(wifi), tcpip_link_name(tcpip)) ;
            last_wifi = wifi ;
            last_tcpip = tcpip ;
        }
        if (tcpip == CYW43_LINK_UP) return 0 ;
        if (tcpip == CYW43_LINK_BADAUTH) { printf("  -> password rejected: check TENNIS_PASSWORD matches on both boards\n") ; return PICO_ERROR_BADAUTH ; }
        if (tcpip == CYW43_LINK_NONET)   { printf("  -> '%s' not found\n", ssid) ; return PICO_ERROR_CONNECT_FAILED ; }
        if (tcpip == CYW43_LINK_FAIL)    { printf("  -> join failed\n") ; return PICO_ERROR_CONNECT_FAILED ; }
        if (dt > CONNECT_ATTEMPT_MS) {
            printf("  -> timed out after %d ms (%s)\n", CONNECT_ATTEMPT_MS,
                   tcpip == CYW43_LINK_JOIN || tcpip == CYW43_LINK_NOIP
                       ? "joined but no IP: the console's DHCP server isn't answering"
                       : "no answer from the access point") ;
            return PICO_ERROR_TIMEOUT ;
        }
        sleep_ms(50) ;
    }
}
// ################### END AI-GENERATED CODE ###################

// Function for connecting to a WiFi access point
int connectWifi(uint32_t country, const char *ssid, const char *pass, uint32_t auth) {

    // ################## BEGIN AI-GENERATED CODE ##################
    // Give a USB serial monitor a moment to attach so the first attempt shows
    absolute_time_t usb_wait = make_timeout_time_ms(WAIT_FOR_USB_MS) ;
    while (!stdio_usb_connected() && !time_reached(usb_wait)) sleep_ms(50) ;
    printf("\n=== WiFi: joining '%s' (WPA2-AES, password %u chars) ===\n", ssid, (unsigned)strlen(pass)) ;
    // ################### END AI-GENERATED CODE ###################

    // Initialize the hardware
    if (cyw43_arch_init_with_country(country)) {
        printf("Failed to initialize hardware.\n") ;
        return 1 ;
    }

    // Make sure the LED is off
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;

    // Put the device into station mode
    cyw43_arch_enable_sta_mode() ;

    // ################## BEGIN AI-GENERATED CODE ##################
    uint8_t mac[6] ;
    cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac) ;
    printf("WiFi chip up. This remote's MAC: %02x:%02x:%02x:%02x:%02x:%02x\n",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]) ;

    // Keep the radio awake. The default power-save mode lets packets sit in the
    // access point for up to ~100 ms, which is longer than a swing.
    cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM) ;

    // The console may still be booting, so keep trying instead of giving up.
    // The LED is on during each attempt and off between attempts.
    for (int attempt = 1 ; ; attempt++) {
        printf("\nAttempt %d:\n", attempt) ;
        scan_and_report(ssid) ;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1) ;
        if (connect_once(ssid, pass, auth) == 0) break ;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;
        // Drop any half-finished join before the next attempt
        cyw43_arch_lwip_begin() ;
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA) ;
        cyw43_arch_lwip_end() ;
        sleep_ms(1000) ;
    }
    printf("=== WiFi connected ===\n") ;
    // ################### END AI-GENERATED CODE ###################

    // Use the LED to indicate connection success
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1) ;

    // Report the IP, netmask, and gateway that we've been assigned
    printf("IP: %s\n", ip4addr_ntoa(netif_ip_addr4(netif_default))) ;
    printf("Mask: %s\n", ip4addr_ntoa(netif_ip_netmask4(netif_default))) ;
    printf("Gateway: %s\n", ip4addr_ntoa(netif_ip_gw4(netif_default))) ;

    return 0 ;
}
