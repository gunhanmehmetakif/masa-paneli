/*******************************************************************************
 * link_mux.cpp - one firmware, both carriers, no switch to throw.
 *
 * This is the whole connection story the panel actually lives:
 *
 *   1. Boot. Try the networks we were told about last time.
 *   2. Got on one? The bridge finds us over Wi-Fi and the cable is free -
 *      it is only supplying power from here on.
 *   3. Didn't? Say so on screen: plug in the cable. The bridge comes up on
 *      USB, sends the networks this PC knows, and we join one.
 *   4. From then on, step 1 succeeds and the cable is never needed again.
 *
 * Nobody chooses a carrier and there is no separate firmware to flash. Wi-Fi
 * carries the conversation whenever a bridge is connected over it; the cable
 * carries it otherwise. The rule is one line in pick_source() and everything
 * else follows from it.
 *
 * Only one carrier is read per turn, deliberately. Feeding two byte streams
 * into one line parser would interleave their lines the moment both had a
 * bridge on them, and the failure would look like corrupted JSON rather than
 * like the design mistake it is.
 ******************************************************************************/
#include "link_proto.h"
#include "link_carrier.h"

#define RX_CHUNK 256

enum Source { SRC_USB, SRC_WIFI };

static Source s_source = SRC_USB;

static void mux_write(const char *line)
{
  if (s_source == SRC_WIFI) wifi_carrier_write(line);
  else                      serial_carrier_write(line);
}

// Serial is the debug mirror only while it is not already the way out -
// otherwise every log line would appear on the cable twice.
static void set_source(Source next)
{
  if (next == s_source) return;
  s_source = next;
  proto_set_debug_mirror(next == SRC_WIFI ? serial_carrier_write : NULL);
}

void link_begin()
{
  serial_carrier_begin();

  // The writer has to exist before anything can log, and the cable is the one
  // carrier that is always there.
  proto_set_writer(mux_write);
  proto_begin();

  wifi_carrier_begin();
}

void link_poll()
{
  wifi_carrier_poll();

  set_source(wifi_carrier_has_peer() ? SRC_WIFI : SRC_USB);

  uint8_t buf[RX_CHUNK];
  size_t n;

  if (s_source == SRC_WIFI)
  {
    while ((n = wifi_carrier_read(buf, sizeof(buf))) > 0) proto_feed(buf, n);
  }
  else
  {
    while ((n = serial_carrier_read(buf, sizeof(buf))) > 0) proto_feed(buf, n);
  }
}

bool link_needs_network()
{
  return wifi_carrier_needs_network();
}
