/*******************************************************************************
 * link_serial.cpp - USB CDC carrier for the desktop link.
 *
 * The COM port on this board is the ESP32-S3's built-in USB Serial/JTAG, so
 * the same cable that powers the panel carries the protocol. Requires
 * ARDUINO_USB_CDC_ON_BOOT=1 (set in platformio.ini), otherwise Serial maps to
 * UART0, whose pins go nowhere on this hardware.
 *
 * Everything this file knows how to do is move bytes. The protocol lives in
 * link_proto.cpp and is shared with every other carrier.
 ******************************************************************************/
#include "link_proto.h"

#define LINK_BAUD  115200

// Drained in one go per link_poll(); sized so a full artwork chunk usually
// leaves the driver queue in a single pass.
#define RX_CHUNK   256

static void serial_write_line(const char *line)
{
  Serial.print(line);
  Serial.print('\n');
}

void link_begin()
{
  // HWCDC::begin() installs a 256-byte receive queue unless one already
  // exists - and a single artwork chunk is four times that, so the cover would
  // arrive shredded no matter how fast the loop drained it. Sizing the queue
  // first is what makes bulk messages survive; begin() then leaves it alone.
  Serial.setRxBufferSize(8192);
  Serial.begin(LINK_BAUD);

  // Writer first: proto_begin() can already have something to say (the PSRAM
  // warning when the icon buffer does not fit), and with no way out that line
  // would be dropped.
  proto_set_writer(serial_write_line);
  proto_begin();
}

void link_poll()
{
  uint8_t buf[RX_CHUNK];

  while (int avail = Serial.available())
  {
    size_t n = Serial.readBytes(buf, avail > RX_CHUNK ? RX_CHUNK : (size_t)avail);
    if (!n) break;
    proto_feed(buf, n);
  }
}
