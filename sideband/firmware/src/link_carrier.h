/*******************************************************************************
 * link_carrier.h - what each carrier offers the mux.
 *
 * Both carriers are compiled into the one firmware and both are alive at once,
 * so neither of them owns link_begin() or link_poll() any more - link_mux.cpp
 * does, and it decides which one is carrying the conversation.
 *
 * The rule is the panel's actual behaviour, stated once here so it is not
 * scattered: Wi-Fi wins whenever a bridge is connected over it, and the cable
 * carries everything otherwise. That is what makes the cable stop being needed
 * the moment the panel is on the network, without anyone switching anything.
 *
 * A carrier hands bytes back rather than pushing them into the protocol, so
 * the mux knows which side they came from and never interleaves two bridges'
 * lines into one parser.
 ******************************************************************************/
#pragma once
#include <Arduino.h>

// --- USB CDC -----------------------------------------------------------------
void   serial_carrier_begin();
size_t serial_carrier_read(uint8_t *buf, size_t cap);
void   serial_carrier_write(const char *line);

// --- Wi-Fi -------------------------------------------------------------------
// `begin` does nothing and reports false when no network is stored: a panel
// that has never been told a network has nothing to try.
bool   wifi_carrier_begin();
void   wifi_carrier_poll();
size_t wifi_carrier_read(uint8_t *buf, size_t cap);
void   wifi_carrier_write(const char *line);

// True while a bridge is connected over TCP. This is what the mux switches on.
bool   wifi_carrier_has_peer();

// True when the panel is not on a network and has no way to get onto one by
// itself - nothing stored, or nothing reachable. The UI turns this into words,
// because a panel sitting silently with no network looks broken rather than
// like a panel waiting to be told something.
bool   wifi_carrier_needs_network();
