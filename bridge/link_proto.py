"""
link_proto.py - the panel wire protocol, carrier-independent.

The mirror of firmware/src/link_proto.cpp: newline-delimited JSON in both
directions, with cover art and menu icons split into base64 chunks. Nothing
here knows what carries the bytes. A carrier supplies four things - is_open,
ensure_open, read, write - and this builds the whole conversation on them.

The wire format itself is documented in firmware/src/link.h, which is the one
place both ends are described together.
"""
import asyncio
import base64
import json

# One chunk of raw pixels before base64. 768 raw bytes encode to exactly 1024
# characters, which is what the firmware's receive line buffer is sized for.
ART_CHUNK_RAW = 768

# The panel drains its receive queue from the LVGL loop, roughly every 5-10 ms.
# Firing a whole cover at once would outrun it however big the queue is, so
# chunks go one per loop turn.
CHUNK_PACING_S = 0.012


class PanelProtocol:
    """Line-oriented JSON over whatever carrier it is handed."""

    def __init__(self, transport):
        self.transport = transport
        self.reopened = False  # a fresh panel has no artwork yet
        self._rx = bytearray()

    def ensure_open(self):
        opened = self.transport.ensure_open()
        if opened and self.transport.just_opened:
            self.transport.just_opened = False
            self._rx.clear()
            self.reopened = True
        return opened

    def send(self, obj):
        if not self.transport.is_open:
            return
        line = json.dumps(obj, ensure_ascii=True) + "\n"
        self.transport.write(line.encode("ascii"))

    async def _send_chunked(self, pixels, header):
        chunks = [pixels[i:i + ART_CHUNK_RAW]
                  for i in range(0, len(pixels), ART_CHUNK_RAW)]
        for index, chunk in enumerate(chunks):
            message = dict(header)
            message.update({
                "i": index, "n": len(chunks),
                "d": base64.b64encode(chunk).decode("ascii"),
            })
            self.send(message)
            await asyncio.sleep(CHUNK_PACING_S)

    async def send_artwork(self, pixels):
        """Push one cover, split into chunks the panel can buffer. None clears."""
        if pixels is None:
            self.send({"t": "art", "n": 0})
            return
        await self._send_chunked(pixels, {"t": "art"})

    async def send_icon(self, index, pixels):
        """Push one menu icon. None means this app has no logo to draw."""
        if pixels is None:
            self.send({"t": "icon", "a": index, "n": 0})
            return
        await self._send_chunked(pixels, {"t": "icon", "a": index})

    def read_commands(self):
        """Return command messages sent by the panel; echo its debug lines."""
        if not self.transport.is_open:
            return []
        self._rx.extend(self.transport.read())

        commands = []
        while b"\n" in self._rx:
            raw, _, rest = self._rx.partition(b"\n")
            self._rx = bytearray(rest)
            line = raw.decode("utf-8", "replace").strip()
            if not line:
                continue
            if not line.startswith("{"):
                print(f"  [panel] {line}", flush=True)
                continue
            try:
                message = json.loads(line)
            except ValueError:
                continue
            if isinstance(message, dict) and "c" in message:
                commands.append(message)
        return commands
