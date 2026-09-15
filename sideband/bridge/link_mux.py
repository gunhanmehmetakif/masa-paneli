"""
link_mux.py - use whichever carrier can reach the panel, without being told.

The mirror of firmware/src/link_mux.cpp, and it has to exist for the panel's
own story to hold together. The panel says "no network, plug in the cable"
when it cannot get online; that is only useful if the bridge is actually
listening on the cable at the time. A bridge pinned to --wifi would be deaf
exactly when the panel is asking for help.

So: try Wi-Fi first because that is the steady state, fall back to USB, and
re-race both every time the link drops. Nobody picks, and the same Startup
shortcut works whether the panel is across the room or plugged in.
"""


class AutoTransport:
    """Wi-Fi if the panel can be found on it, the cable otherwise."""

    def __init__(self, tcp, serial):
        # Ordered best-first. Wi-Fi leads: when it works the cable is only
        # supplying power, and that is where the panel normally lives.
        self._options = (tcp, serial)
        self.active = None

    @property
    def name(self):
        # Callers ask this to decide whether it is safe to send credentials,
        # so with nothing open it must not claim to be the cable.
        return self.active.name if self.active else "?"

    @property
    def just_opened(self):
        return self.active.just_opened if self.active else False

    @just_opened.setter
    def just_opened(self, value):
        if self.active:
            self.active.just_opened = value

    @property
    def is_open(self):
        return self.active is not None and self.active.is_open

    def ensure_open(self):
        if self.active is not None:
            if self.active.is_open:
                return True
            # It dropped. Go back to racing both rather than clinging to the
            # one that just failed - a panel that moved onto Wi-Fi should be
            # picked up there without anyone restarting the bridge.
            self.active = None

        for option in self._options:
            if option.ensure_open():
                self.active = option
                return True
        return False

    def read(self):
        return self.active.read() if self.active else b""

    def write(self, data):
        if self.active:
            self.active.write(data)

    def close(self, why):
        if self.active:
            self.active.close(why)
            self.active = None
