/**
 * ECE 5730 Final Project: COBS framing and CRC-16 for the console <-> web
 * page link. The web app's src/protocol.ts has the same functions; both must
 * produce identical bytes for the test vectors in PLAN.md.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-12, following PLAN.md.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include "cobs.h"

// Each code byte says how far it is to the next zero in the original data:
// copy (code - 1) bytes, then a zero, except after a full 0xFF run or at the
// end. Example: 11 00 22 -> 02 11 02 22.
size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out)
{
    size_t code_idx = 0, o = 1;
    uint8_t code = 1;
    for (size_t i = 0; i < len; i++) {
        if (in[i] == 0) {
            out[code_idx] = code;
            code_idx = o++;
            code = 1;
        } else {
            out[o++] = in[i];
            code++;
        }
    }
    out[code_idx] = code;
    return o;
}

size_t cobs_decode(const uint8_t *in, size_t len, uint8_t *out)
{
    size_t i = 0, o = 0;
    while (i < len) {
        uint8_t code = in[i++];
        if (code == 0 || i + code - 1 > len) return 0;
        for (uint8_t k = 1; k < code; k++) out[o++] = in[i++];
        if (code != 0xFF && i < len) out[o++] = 0;
    }
    return o;
}

uint16_t crc16_ccitt(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (int k = 0; k < 8; k++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}
// ################### END AI-GENERATED CODE ###################
