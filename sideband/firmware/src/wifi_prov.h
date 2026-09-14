/*******************************************************************************
 * wifi_prov.h - BLE provisioning, for when there is no cable and no network.
 *
 * The bridge can push credentials down the USB cable (wifi_store.h), which
 * covers the panel sitting next to the PC. This covers the other case: a panel
 * on a shelf, powered from a wall socket, on a network it has never seen.
 *
 * Espressif's own provisioning protocol over BLE, so the phone side is their
 * published app and we write no client. It matters that this is their protocol
 * rather than a GATT service of our own: credentials are exchanged after an
 * X25519 handshake keyed by a proof-of-possession string (Security1), so the
 * password is never in the air in the clear. A hand-rolled service sending
 * JSON would hand the Wi-Fi password to anyone in the room with a sniffer.
 *
 * Bluetooth is not kept running. It starts only when the panel cannot get onto
 * any network, and the scheme handler hands the whole BT stack's memory back
 * once provisioning finishes - so the steady state costs nothing. The price is
 * that a second provisioning round needs a reboot, which is the right trade
 * for a panel that is normally provisioned once.
 ******************************************************************************/
#pragma once
#include <Arduino.h>

// Advertise and wait for a phone. Credentials that arrive are written to the
// Wi-Fi store, so the carrier picks them up the same way it would from the
// cable. Safe to call twice; the second call does nothing.
void wifi_prov_begin();

// True between wifi_prov_begin() and the end of provisioning.
bool wifi_prov_active();

// What the phone has to be told: the BLE device name, and the string that
// keys the handshake. Both are derived from the MAC, so they are stable for
// this board and different from the next one's.
const char *wifi_prov_service_name();
const char *wifi_prov_pop();
