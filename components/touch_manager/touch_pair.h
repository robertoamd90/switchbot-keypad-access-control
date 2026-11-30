// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "host/ble_hs.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TOUCH_NFC_SCAN_RUNNING,
    TOUCH_NFC_SCAN_PASS,
    TOUCH_NFC_SCAN_FAIL,
    TOUCH_NFC_SCAN_INCONCLUSIVE
} touch_nfc_scan_outcome_t;

typedef struct {
    touch_nfc_scan_outcome_t outcome;
    // Session mode was reported as GCM. The handshake suffix is not verified;
    // verified_replies counts occupancy response tags checked with skac_touch.
    bool connected, gcm_session_open, have_status;
    uint8_t last_status;
    // Public framing metadata only. No handshake bytes/nonces are retained.
    bool session_reply_seen, session_mode_reported;
    uint16_t session_reply_length;
    uint8_t session_reply_status, session_reply_mode;
    uint16_t scanned, occupied_count, empty_count;
    uint16_t verified_replies, verification_failures;
    uint8_t occupied[100];
    char phase[48];
    char error[96];
} touch_nfc_scan_report_t;

typedef void (*touch_nfc_scan_update_fn)(const touch_nfc_scan_report_t *report);

// Provisioning only. Manufacturer CTR exchange is not runtime authentication.
esp_err_t touch_pair_run(uint8_t own_address_type, const ble_addr_t *target,
    const uint8_t communication_key[16], uint8_t slot, const uint8_t shared_key[16],
    const uint8_t lock_mac[6], const char **error, void (*progress)(unsigned,const char *));

// Read-only diagnostic against one already-associated keypad using its existing
// key ID 0x88. Walks only NFC occupancy slots 0..99 and never requests card data.
// Runs on a worker task and reports bounded progress through update. Every slot
// starts with a fresh 0x88 GCM session; CTR and unsupported modes are refused.
esp_err_t touch_nfc_scan_run(uint8_t own_address_type, const ble_addr_t *target,
    const uint8_t shared_key[16], touch_nfc_scan_report_t *report,
    touch_nfc_scan_update_fn update);
