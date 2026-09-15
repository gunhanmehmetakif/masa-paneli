/*******************************************************************************
 * link_serial.cpp - USB CDC carrier.
 *
 * The COM port on this board is the ESP32-S3's built-in USB Serial/JTAG, so
 * the same cable that powers the panel carries the protocol. Requires
 * ARDUINO_USB_CDC_ON_BOOT=1 (set in platformio.ini), otherwise Serial maps to
 * UART0, whose pins go nowhere on this hardware.
 *
 * This carrier is always up. It is how a panel with no network is reached, and
 * how it is told one - so it is never switched off, only stopped being used
 * once Wi-Fi has a bridge on it. See link_carrier.h.
 ******************************************************************************/
#include "link_carrier.h"

#define LINK_BAUD  115200

void serial_carrier_begin()
{
  // HWCDC::begin() installs a 256-byte receive queue unless one already
  // exists - and a single artwork chunk is four times that, so the cover would
  // arrive shredded no matter how fast the loop drained it. Sizing the queue
  // first is what makes bulk messages survive; begin() then leaves it alone.
  Serial.setRxBufferSize(8192);
  Serial.begin(LINK_BAUD);
}

size_t serial_carrier_read(uint8_t *buf, size_t cap)
{
  int avail = Serial.available();
  if (avail <= 0) return 0;
  if ((size_t)avail > cap) avail = (int)cap;
  return Serial.readBytes(buf, (size_t)avail);
}

void serial_carrier_write(const char *line)
{
  Serial.print(line);
  Serial.print('\n');
}
