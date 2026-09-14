/*******************************************************************************
 * link_proto.h - the half of the link that does not know what carries it.
 *
 * link.h is the face the UI sees. This header is the face a *carrier* sees:
 * hand the protocol the bytes that arrived, tell it how to write a line back,
 * and it does everything else - line framing, JSON, base64, artwork and icon
 * reassembly, the connected/disconnected timeout, and every callback declared
 * in link.h.
 *
 * The split is what makes a second carrier cheap. Wi-Fi or BLE means writing
 * the handful of functions below and nothing more; none of the protocol is
 * copied, so none of it can drift between carriers.
 *
 * A carrier owns link_begin() and link_poll() from link.h. Everything else in
 * link.h is implemented once, here.
 ******************************************************************************/
#pragma once
#include "link.h"

// How a carrier puts one line on the wire. The line arrives NUL-terminated
// and without its newline; appending the terminator is the carrier's job,
// because what ends a line differs once the carrier is not a serial port.
typedef void (*LinkWriter)(const char *line);

// Allocate the reassembly buffers and clear all state. A carrier calls this
// from its link_begin(), before any traffic can arrive.
void proto_begin();

// Install the way out. Before a carrier installs one the protocol silently
// drops what it sends, which is the right thing during bring-up.
void proto_set_writer(LinkWriter writer);

// Push in however many bytes arrived. The protocol finds line boundaries
// itself, so a carrier never has to hold a whole line - it can pass along one
// byte or a whole packet.
void proto_feed(const uint8_t *data, size_t len);

// Debug text out, printf-style and without a trailing newline in the format.
// It leaves through the same writer as the protocol: by the wire contract any
// line that is not a JSON object is log text, and the bridge records it
// verbatim. That is what keeps Serial.println()-style debugging working after
// the carrier stops being a serial port.
void link_log(const char *fmt, ...);
