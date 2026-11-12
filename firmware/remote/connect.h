// Includes
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

// ################## BEGIN AI-GENERATED CODE ##################
// Wifi information: the console's access point, from tennis_net.h
#include "tennis_net.h"
#define WIFI_SSID     TENNIS_SSID
#define WIFI_PASSWORD TENNIS_PASSWORD
// ################### END AI-GENERATED CODE ###################
uint32_t country = CYW43_COUNTRY_USA ;
uint32_t auth = CYW43_AUTH_WPA2_MIXED_PSK ;

// Function for connecting to a WiFi access point
int connectWifi(uint32_t country, const char *ssid, const char *pass, uint32_t auth) {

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
    // Keep the radio awake. The default power-save mode lets packets sit in the
    // access point for up to ~100 ms, which is longer than a swing.
    cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM) ;

    // The console may still be booting, so keep trying instead of giving up.
    // The LED blinks once per attempt.
    while (1) {
        printf("Attempting connection to %s . . . \n", ssid) ;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1) ;
        if (cyw43_arch_wifi_connect_timeout_ms(ssid, pass, auth, 10000) == 0) break ;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0) ;
        printf("Failed, retrying\n") ;
        sleep_ms(1000) ;
    }
    // ################### END AI-GENERATED CODE ###################

    // Use the LED to indicate connection success
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1) ;

    // Report the IP, netmask, and gateway that we've been assigned
    printf("IP: %s\n", ip4addr_ntoa(netif_ip_addr4(netif_default))) ;
    printf("Mask: %s\n", ip4addr_ntoa(netif_ip_netmask4(netif_default))) ;
    printf("Gateway: %s\n", ip4addr_ntoa(netif_ip_gw4(netif_default))) ;

    return 0 ;
}
