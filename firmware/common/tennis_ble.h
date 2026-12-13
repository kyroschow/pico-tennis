/**
 * ECE 5730 Final Project: the tennis service's attribute handles.
 *
 * Both the remotes (GATT server) and the console (GATT client) build
 * tennis.h from common/tennis.gatt (pico_btstack_make_gatt_header in
 * firmware/CMakeLists.txt), so the handles agree and the console doesn't
 * need to discover them. Include this in one .c file only: tennis.h also
 * defines the database itself (profile_data).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-04.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TENNIS_BLE_H
#define TENNIS_BLE_H

#include "tennis.h"   // generated from tennis.gatt

// TX: remote -> console, notifications of tennis_pkt_t
#define TENNIS_TX_VALUE_HANDLE \
    ATT_CHARACTERISTIC_7e550001_4760_5730_a11c_7e9915000000_01_VALUE_HANDLE
// TX's client configuration: the console writes 1 here to turn notifications on
#define TENNIS_TX_CCCD_HANDLE \
    ATT_CHARACTERISTIC_7e550001_4760_5730_a11c_7e9915000000_01_CLIENT_CONFIGURATION_HANDLE
// RX: console -> remote, writes without response of tennis_pkt_t
#define TENNIS_RX_VALUE_HANDLE \
    ATT_CHARACTERISTIC_7e550002_4760_5730_a11c_7e9915000000_01_VALUE_HANDLE

#endif
// ################### END AI-GENERATED CODE ###################
