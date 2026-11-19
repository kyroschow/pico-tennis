/**
 * ECE 5730 Final Project: messages between the tennis console and the web
 * page, sent over the console's USB serial port (Web Serial on the page).
 *
 * The console is a bridge: it forwards every packet the remotes send over
 * WiFi to the page, and relays the page's haptic commands back to the
 * remotes. The page runs the game, graphics and sound.
 *
 * Every message is an envelope:
 *   [version][type][payload ...][CRC-16 lo][CRC-16 hi]
 * COBS-encoded (so it contains no 0x00) and followed by one 0x00 delimiter.
 * See cobs.h and PLAN.md ("The protocol").
 *
 * The web app's src/protocol.ts mirrors this file. Change both in the same
 * commit, and bump WEB_PROTO_VERSION whenever any layout changes.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-12, following PLAN.md. Protocol v2 (2026-11-19): the remote packet
grew to 20 bytes.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef WEB_PROTO_H
#define WEB_PROTO_H

#include <stdint.h>
#include <stddef.h>   // offsetof
#include "tennis_net.h"

#define WEB_PROTO_VERSION 2

// Envelope = 2 header bytes + payload + 2 CRC bytes, at most 254 bytes so a
// COBS run never needs splitting (see cobs.c)
#define WEB_MAX_ENVELOPE  254
#define WEB_MAX_PAYLOAD   (WEB_MAX_ENVELOPE - 4)
#define WEB_MAX_LOG_LEN   200

// Types 0x80 and up go from the page to the console
enum web_msg_type {
    // console -> page
    MSG_REMOTE_PKT = 0x01,  // web_remote_pkt_t: one remote packet, forwarded as it arrived
    MSG_PONG       = 0x02,  // web_pong_t: reply to MSG_PING
    MSG_LOG        = 0x03,  // text, 0..WEB_MAX_LOG_LEN bytes, no terminator
    // page -> console
    MSG_PING       = 0x81,  // web_ping_t
    MSG_HAPTIC     = 0x82   // web_haptic_t: buzz one remote's motor
};

// A remote's UDP packet (tennis_net.h), unchanged, with the console's clock
// at arrival. Heartbeats are forwarded too, so the page can tell when a
// remote goes quiet (REMOTE_TIMEOUT_MS).
typedef struct {
    uint32_t     console_ms;  //  0  console clock (ms since boot) when the packet arrived
    tennis_pkt_t pkt;         //  4  20 bytes, layout in tennis_net.h
} web_remote_pkt_t;           // 24 B
_Static_assert(sizeof(web_remote_pkt_t) == 24, "web_remote_pkt_t layout");
_Static_assert(offsetof(web_remote_pkt_t, pkt) == 4, "web_remote_pkt_t layout");

typedef struct {
    uint8_t  player;       // 1 or 2
    uint8_t  reserved;
    uint16_t duration_ms;  // how long to run the motor
} web_haptic_t;            // 4 B
_Static_assert(sizeof(web_haptic_t) == 4, "web_haptic_t layout");

typedef struct { uint32_t browser_ms; uint32_t console_ms; } web_pong_t;  // 8 B
typedef struct { uint32_t browser_ms; } web_ping_t;                       // 4 B
_Static_assert(sizeof(web_pong_t) == 8, "web_pong_t layout");

#endif
// ################### END AI-GENERATED CODE ###################
