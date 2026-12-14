/*******************************************************************************
 * wifi_store.h - the networks the panel is allowed to join, kept in NVS.
 *
 * A list rather than one entry, and that is the whole point. The panel's radio
 * is 2.4 GHz only, so it cannot even see a 5 or 6 GHz SSID - which means the
 * desktop cannot decide for it. Whoever provisions sends candidates; the panel
 * scans and joins whatever it can actually find. The only side that knows what
 * is reachable is the one holding the antenna.
 *
 * Filled over the link (the bridge pushes what Windows has saved) or, later,
 * over BLE. Both end up here, so the carrier that delivered a password stops
 * mattering the moment it is stored.
 *
 * This compiles into every build, carrier or not: credentials stored by the
 * USB firmware are still there after flashing the Wi-Fi one.
 ******************************************************************************/
#pragma once
#include <Arduino.h>

#define WIFI_MAX_NETS  8
#define WIFI_SSID_LEN  33   // 32 + NUL
#define WIFI_PSK_LEN   64

struct WifiNet
{
  char ssid[WIFI_SSID_LEN];
  char psk[WIFI_PSK_LEN];
};

// Open NVS and start listening for credential messages on the link. Call
// before link_begin(), because a Wi-Fi carrier reads the list while coming up.
void wifi_store_begin();

uint8_t wifi_store_count();

// `index` < wifi_store_count(). False if there is nothing there.
bool wifi_store_get(uint8_t index, WifiNet &out);

// Add, or replace the password of an SSID already on the list. False when the
// list is full or the arguments do not fit.
bool wifi_store_add(const char *ssid, const char *psk);

void wifi_store_clear();

// Fired after the list changes, so a Wi-Fi carrier can pick up a network it
// was not told about at boot.
void wifi_store_on_change(void (*cb)());
