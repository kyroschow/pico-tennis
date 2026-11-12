/**
 * ECE 5730 Final Project: TinyUSB configuration for the console. One CDC
 * (USB serial) interface that carries the COBS-framed messages to the web
 * page. stdio stays on the UART, so nothing else writes to this port.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-12, following PLAN.md, based on the SDK's pico_stdio_usb tusb_config.h.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

// CFG_TUSB_MCU and CFG_TUSB_OS come from the SDK's tinyusb_device target

#define CFG_TUSB_RHPORT0_MODE   (OPT_MODE_DEVICE)
#define CFG_TUD_ENDPOINT0_SIZE  64

#define CFG_TUD_CDC             1
#define CFG_TUD_MSC             0
#define CFG_TUD_HID             0
#define CFG_TUD_MIDI            0
#define CFG_TUD_VENDOR          0

// Room for a few 54-byte STATE messages, so a slow host poll doesn't force a
// drop on every frame
#define CFG_TUD_CDC_RX_BUFSIZE  256
#define CFG_TUD_CDC_TX_BUFSIZE  256
#define CFG_TUD_CDC_EP_BUFSIZE  64

#endif
// ################### END AI-GENERATED CODE ###################
