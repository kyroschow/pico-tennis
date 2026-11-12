/**
 * ECE 5730 Final Project: motion-controlled tennis on three Pico W boards.
 *
 * Shared by the console and both remotes: the WiFi network the console
 * creates, the UDP port, and the packet format sent over it.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-10-31 while setting up the project skeleton.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TENNIS_NET_H
#define TENNIS_NET_H

#include <stdint.h>

// The console runs this access point and every remote joins it. Change both
// before demo day so you don't collide with another group's network.
// WPA2 needs a password of at least 8 characters.
#define TENNIS_SSID     "PicoTennis"
#define TENNIS_PASSWORD "ece5730tennis"

// One port for everything. The console listens on it for remote packets, and
// each remote listens on it for packets from the console (haptic feedback).
#define TENNIS_UDP_PORT 4760

// Every packet starts with this byte so stray traffic on the port is ignored
#define TENNIS_MAGIC 0x7E

enum tennis_pkt_type {
    // remote -> console
    PKT_HEARTBEAT = 1, // sent every HEARTBEAT_MS so the page knows the remote is alive
    PKT_SWING     = 2, // a swing was detected; see the swing fields below
    PKT_BUTTON    = 3, // serve button pressed
    // console -> remote
    PKT_HAPTIC    = 10 // buzz the motor for duration_ms
};

// Remotes send a heartbeat this often; the page (via the console) marks a remote
// disconnected if it hears nothing for REMOTE_TIMEOUT_MS.
#define HEARTBEAT_MS      500
#define REMOTE_TIMEOUT_MS 2000

// Fixed 16-byte packet. Both ends are the same little-endian Cortex-M0+ built
// by the same compiler, so the struct is sent as raw bytes. Every field sits at
// its natural alignment, so packing adds no unaligned accesses. The console
// forwards it unchanged to the web page (web_proto.h).
typedef struct __attribute__((packed)) {
    uint8_t  magic;        // TENNIS_MAGIC
    uint8_t  type;         // enum tennis_pkt_type
    uint8_t  player;       // 1 or 2
    uint8_t  seq;          // increments per packet, to spot drops
    uint32_t remote_ms;    // sender's clock (ms since boot) when the event happened
    int16_t  peak_dps;     // SWING: peak rate on the swing axis, deg/s. Sign = forehand (+) / backhand (-)
    uint16_t duration_ms;  // SWING: time above the start threshold. HAPTIC: buzz length
    int16_t  pitch_cdeg;   // orientation at the event, hundredths of a degree
    int16_t  roll_cdeg;
} tennis_pkt_t;

_Static_assert(sizeof(tennis_pkt_t) == 16, "tennis_pkt_t must stay 16 bytes");

#endif
// ################### END AI-GENERATED CODE ###################
