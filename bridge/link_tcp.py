"""
link_tcp.py - Wi-Fi carrier for the panel link.

The panel listens and this connects to it. Two reasons, both measured rather
than assumed: Windows rates this machine's network Public, so a process that
listens gets a firewall prompt and one that dials out does not; and the bridge
is the half that restarts constantly, so the reconnect logic belongs here.

Finding the panel without a fixed address is three mechanisms, tried in the
order they are cheap:

    1. the address that worked last time, remembered on disk
    2. mDNS - python-zeroconf speaks it itself, so no Bonjour install
    3. a UDP beacon the panel broadcasts every two seconds

Two and three overlap on purpose. Multicast quietly disappears on guest
networks, phone hotspots and some mesh routers, and a panel that cannot be
found is indistinguishable from a panel that is broken.
"""
import json
import os
import socket
import time

from zeroconf import ServiceBrowser, ServiceListener, Zeroconf

TCP_PORT = 3141
BEACON_PORT = 3142
SERVICE_TYPE = "_sideband._tcp.local."

RECONNECT_S = 2.0
CONNECT_TIMEOUT_S = 1.5

# Where the last working address is remembered, so a restart usually skips
# discovery entirely.
_CACHE = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".panel_addr")


class _Listener(ServiceListener):
    """Records the panel's address as zeroconf notices it come and go."""

    def __init__(self):
        self.address = None

    def _take(self, zc, type_, name):
        info = zc.get_service_info(type_, name, timeout=1000)
        if not info:
            return
        for raw in info.addresses:
            self.address = (socket.inet_ntoa(raw), info.port or TCP_PORT)
            return

    def add_service(self, zc, type_, name):
        self._take(zc, type_, name)

    def update_service(self, zc, type_, name):
        self._take(zc, type_, name)

    def remove_service(self, zc, type_, name):
        self.address = None


class TcpTransport:
    """Wi-Fi carrier: finds the panel, dials it, moves bytes."""

    name = "WiFi"

    def __init__(self, address=None):
        # A fixed "host:port" pins the panel and turns discovery off, which is
        # only useful when debugging discovery itself.
        self.fixed = address
        self.sock = None
        self.just_opened = False
        self._next_try = 0.0
        self._last_wait = None

        self._zc = None
        self._listener = None
        self._beacon = None

    # ---------------------------------------------------------- discovery ---
    def _start_discovery(self):
        if self._zc is None:
            try:
                self._zc = Zeroconf()
                self._listener = _Listener()
                ServiceBrowser(self._zc, SERVICE_TYPE, self._listener)
            except Exception as exc:
                print(f"[kesif] mDNS baslamadi: {exc}", flush=True)
                self._zc = False  # do not keep retrying a broken stack

        if self._beacon is None:
            try:
                sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                sock.bind(("", BEACON_PORT))
                sock.setblocking(False)
                self._beacon = sock
            except Exception as exc:
                print(f"[kesif] UDP dinlenemedi: {exc}", flush=True)
                self._beacon = False

    def _from_beacon(self):
        """Newest beacon datagram, if one is waiting. Never blocks."""
        if not self._beacon:
            return None
        found = None
        while True:
            try:
                data, sender = self._beacon.recvfrom(256)
            except (BlockingIOError, OSError):
                break
            try:
                msg = json.loads(data.decode("utf-8", "replace"))
            except ValueError:
                continue
            if msg.get("sideband"):
                # Trust the sender's address over the one in the payload: it
                # cannot be stale, and behind NAT the two disagree.
                found = (sender[0], int(msg.get("port", TCP_PORT)))
        return found

    def _cached(self):
        try:
            with open(_CACHE, encoding="ascii") as handle:
                host, port = handle.read().strip().split(":")
                return (host, int(port))
        except Exception:
            return None

    def _remember(self, address):
        try:
            with open(_CACHE, "w", encoding="ascii") as handle:
                handle.write(f"{address[0]}:{address[1]}")
        except Exception:
            pass

    def _candidates(self):
        """Addresses worth trying this round, cheapest first."""
        if self.fixed:
            host, _, port = self.fixed.partition(":")
            return [(host, int(port or TCP_PORT))]

        self._start_discovery()
        seen = []
        for address in (self._from_beacon(),
                        self._listener.address if self._listener else None,
                        self._cached()):
            if address and address not in seen:
                seen.append(address)
        return seen

    # ----------------------------------------------------------- carrier ---
    @property
    def is_open(self):
        return self.sock is not None

    def ensure_open(self):
        if self.sock is not None:
            return True
        if time.monotonic() < self._next_try:
            return False
        self._next_try = time.monotonic() + RECONNECT_S

        candidates = self._candidates()
        if not candidates:
            self._wait_message("[bekleniyor] panel araniyor (mDNS + UDP)")
            return False

        for address in candidates:
            try:
                sock = socket.create_connection(address, CONNECT_TIMEOUT_S)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                sock.setblocking(False)
                self.sock = sock
                self.just_opened = True
                self._last_wait = None
                self._remember(address)
                print(f"[baglandi] {address[0]}:{address[1]}", flush=True)
                return True
            except Exception as exc:
                self._wait_message(f"[bekleniyor] {address[0]}: {exc}")
        return False

    def _wait_message(self, message):
        """Say it once, not once per reconnect tick."""
        if message != self._last_wait:
            self._last_wait = message
            print(message, flush=True)

    def read(self):
        if self.sock is None:
            return b""
        chunks = []
        while True:
            try:
                data = self.sock.recv(4096)
            except BlockingIOError:
                break
            except Exception as exc:
                self.close(str(exc))
                break
            if not data:
                self.close("panel soketi kapatti")
                break
            chunks.append(data)
        return b"".join(chunks)

    def write(self, data):
        if self.sock is None:
            return
        try:
            self.sock.sendall(data)
        except Exception as exc:
            self.close(str(exc))

    def close(self, why):
        if self.sock is not None:
            try:
                self.sock.close()
            except Exception:
                pass
        self.sock = None
        print(f"[koptu] {why}", flush=True)

    def shutdown(self):
        """Release the discovery sockets; the run loop never returns, but
        tests and --list do."""
        if self._zc:
            try:
                self._zc.close()
            except Exception:
                pass
        if self._beacon:
            try:
                self._beacon.close()
            except Exception:
                pass
