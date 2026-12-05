/**
 * ECE 5730 Final Project: BTstack configuration, shared by the console
 * (central, TENNIS_BLE_CENTRAL set by CMake) and the remotes (peripherals).
 *
 * Follows Hunter Adams' GATT server/client demos and the Pico SDK's
 * btstack_config_common.h: no malloc (fixed pools), and few controller
 * buffers with host flow control, so the CYW43's shared bus doesn't overrun.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-04.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TENNIS_BTSTACK_CONFIG_H
#define TENNIS_BTSTACK_CONFIG_H

#ifndef ENABLE_BLE
#error "link pico_btstack_ble"
#endif

#define ENABLE_LOG_ERROR
#define ENABLE_PRINTF_HEXDUMP

#ifdef TENNIS_BLE_CENTRAL
// The console: a central with a GATT client per remote. One spare connection
// for a remote that reconnects before its old link has timed out.
#define ENABLE_LE_CENTRAL
#define MAX_NR_HCI_CONNECTIONS 3
#define MAX_NR_GATT_CLIENTS    3
#else
// A remote: a peripheral with one connection, the console
#define ENABLE_LE_PERIPHERAL
#define MAX_NR_HCI_CONNECTIONS 1
#define MAX_NR_GATT_CLIENTS    0
#endif

// Buffers and sizes
#define HCI_OUTGOING_PRE_BUFFER_SIZE  4
#define HCI_ACL_PAYLOAD_SIZE          (255 + 4)
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT  4
#define MAX_NR_SM_LOOKUP_ENTRIES      3
#define MAX_NR_WHITELIST_ENTRIES      4
#define MAX_NR_LE_DEVICE_DB_ENTRIES   4

// Limit the controller buffers the stack uses, to avoid a CYW43 shared bus overrun
#define MAX_NR_CONTROLLER_ACL_BUFFERS 3
#define MAX_NR_CONTROLLER_SCO_PACKETS 3

// Controller-to-host flow control, for the same reason
#define ENABLE_HCI_CONTROLLER_TO_HOST_FLOW_CONTROL
#define HCI_HOST_ACL_PACKET_LEN  (255 + 4)
#define HCI_HOST_ACL_PACKET_NUM  3
#define HCI_HOST_SCO_PACKET_LEN  120
#define HCI_HOST_SCO_PACKET_NUM  3

// Device databases in flash (TLV). Nothing pairs or bonds, so nothing is written.
#define NVM_NUM_DEVICE_DB_ENTRIES 4
#define NVM_NUM_LINK_KEYS         4

// No malloc: a fixed-size attribute database
#define MAX_ATT_DB_SIZE 512

// HAL
#define HAVE_EMBEDDED_TIME_MS
#define HAVE_ASSERT
#define HCI_RESET_RESEND_TIMEOUT_MS 1000
#define ENABLE_SOFTWARE_AES128
#define ENABLE_MICRO_ECC_FOR_LE_SECURE_CONNECTIONS

#endif
// ################### END AI-GENERATED CODE ###################
