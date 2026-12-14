"""
link_serial.py - USB CDC carrier for the panel link.

Finds the panel's port and moves bytes. It has no idea what those bytes mean;
the protocol on top lives in link_proto.py and is shared with every carrier.

The board's COM port is the ESP32-S3's built-in USB Serial/JTAG, not a CH340,
which is why the panel is found by Espressif's VID rather than by port number.
COM3 and COM4 on this machine are Bluetooth serial ports, and talking to one
of those looks exactly like a panel that never answers.
"""
import time

import serial
import serial.tools.list_ports

ESPRESSIF_VID = 0x303A  # ESP32-S3 built-in USB Serial/JTAG
BAUD = 115200
RECONNECT_S = 2.0


def list_ports():
    """Every serial port on the machine. Used by --list."""
    return list(serial.tools.list_ports.comports())


def find_panel_port():
    """Prefer an Espressif USB Serial/JTAG device; fall back to any USB serial."""
    ports = list_ports()
    for p in ports:
        if p.vid == ESPRESSIF_VID:
            return p.device
    for p in ports:
        if p.vid is not None:
            return p.device
    return None


class SerialTransport:
    """USB CDC carrier with transparent reconnect."""

    name = "USB"

    def __init__(self, port=None):
        self.port = port
        self.ser = None
        # One-shot: set on a fresh open, read and cleared by the protocol,
        # which needs to know the panel came up empty and wants its artwork.
        self.just_opened = False
        self._next_try = 0.0
        self._last_wait = None

    @property
    def is_open(self):
        return self.ser is not None

    def ensure_open(self):
        if self.ser is not None:
            return True
        if time.monotonic() < self._next_try:
            return False
        self._next_try = time.monotonic() + RECONNECT_S

        port = self.port or find_panel_port()
        if not port:
            return False
        try:
            ser = serial.Serial()
            ser.port = port
            ser.baudrate = BAUD
            ser.timeout = 0
            # Leave the handshake lines low: on the S3's native USB CDC these
            # are what esptool wiggles to force download mode.
            ser.dtr = False
            ser.rts = False
            ser.open()
            self.ser = ser
            self.just_opened = True
            self._last_wait = None
            print(f"[baglandi] {port}", flush=True)
            return True
        except Exception as exc:
            message = f"[bekleniyor] {port}: {exc}"
            if message != self._last_wait:
                self._last_wait = message
                print(message, flush=True)
            return False

    def read(self):
        """Whatever has arrived, possibly nothing. Drops the link on failure."""
        if self.ser is None:
            return b""
        try:
            waiting = self.ser.in_waiting
            return self.ser.read(waiting) if waiting else b""
        except Exception as exc:
            self.close(str(exc))
            return b""

    def write(self, data):
        if self.ser is None:
            return
        try:
            self.ser.write(data)
        except Exception as exc:
            self.close(str(exc))

    def close(self, why):
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
        self.ser = None
        print(f"[koptu] {why}", flush=True)
