#!/usr/bin/env python3
"""
Sideband desktop bridge.

Mirrors the PC's current media session onto the JC4827W543 panel and applies
the transport commands the panel sends back. Works with anything that registers
with Windows' SMTC (Spotify, Chrome/YouTube, VLC, Groove, ...) - the same
sessions the Win+G / media-key overlay controls.

Wire format is newline-delimited JSON over the panel's USB CDC port, matching
firmware/src/link.h:

    bridge -> panel   {"t":"np","title":...,"artist":...,"src":...,
                       "playing":bool,"pos":ms,"dur":ms,"has":bool}
    panel  -> bridge  {"c":"toggle"} | {"c":"next"} | {"c":"prev"}

Any non-JSON line from the panel is firmware debug output and is echoed to the
console rather than parsed.

Usage:
    python sideband_bridge.py               # auto-detect the panel
    python sideband_bridge.py --port COM11
    python sideband_bridge.py --list        # show candidate ports and exit
    pythonw sideband_bridge.py --log bridge.log     # windowless, for autostart
"""

import argparse
import asyncio
import base64
import ctypes
import glob
import hashlib
import io
import json
import os
import sys
import time
import unicodedata
import warnings
from datetime import datetime, timedelta, timezone

# pycaw pulls in comtypes, which calls CoInitializeEx as it is imported and by
# default asks for a single-threaded apartment. WinRT's async calls need an MTA:
# inside an STA, opening the cover-art stream blocks forever and takes the whole
# bridge with it. This flag is read by comtypes at import time, so it has to be
# set before anything imports it - hence up here rather than next to the volume
# code that actually pulls pycaw in.
sys.coinit_flags = 0  # COINIT_MULTITHREADED

import serial
import serial.tools.list_ports

import appfocus
import appicons

from winrt.windows.devices.enumeration import (
    DeviceInformation,
    DeviceInformationKind,
)
from winrt.windows.foundation import IPropertyValue, PropertyType
from winrt.windows.storage.streams import DataReader
from winrt.windows.media.control import (
    GlobalSystemMediaTransportControlsSessionManager as MediaManager,
    GlobalSystemMediaTransportControlsSessionPlaybackStatus as PlaybackStatus,
)

ESPRESSIF_VID = 0x303A  # ESP32-S3 built-in USB Serial/JTAG
BAUD = 115200
POLL_S = 0.4        # how often we sample the desktop and push a frame
RECONNECT_S = 2.0

# Must match the buffer sizes in firmware/src/link.h, minus the NUL.
TITLE_MAX = 63
ARTIST_MAX = 63
SOURCE_MAX = 31
# Playback devices and media sessions the system page can show, and how wide
# each of its buttons is - DEV_MAX / DEV_NAME_LEN in link.h.
DEV_MAX = 4
DEV_NAME_MAX = 21
SYS_S = 1.0        # how often the system frame goes out
LISTS_S = 3.0      # how often the device and session lists are re-checked

# Entries for the panel's quick-launch menu - APP_MAX / APP_NAME_LEN in link.h.
APP_MAX = 6
APP_NAME_MAX = 23
# Menu icon, square - ICON_SIZE / ICON_BYTES in link.h. Three bytes a pixel:
# RGB565 plus the alpha LVGL needs to composite the logo onto its own tile.
# These are logos, not photographs, and a plate painted behind one looks
# pasted on.
ICON_SIZE = 44
ICON_BYTES = ICON_SIZE * ICON_SIZE * 3

# Logos that ship with the panel, preferred over whatever Windows has: a
# hand-picked PNG beats one scraped out of a Store package or an .exe.
_ICONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "icons")

_START_MENU = r"%APPDATA%\Microsoft\Windows\Start Menu\Programs"

# What that menu offers, as (label, launch candidates, icon candidates). The
# panel never learns a path or even a name: it draws the logo and sends back an
# index, so adding an entry here costs no firmware.
#
# Launch candidates are tried best-first - an installed program before the web
# app of the same name. They are globbed rather than tested literally, because
# Windows translates the Start Menu's own folders: Chrome's web apps sit under
# "Chrome Uygulamalari" here and "Chrome Apps" on an English install. A "*" in
# the folder position survives that; a hardcoded name does not. A "shell:"
# target is a Store app, which has no file to point at, and is passed to the
# shell untouched.
#
# Icon candidates take the same globs plus "appx:<package>\<asset>" for Store
# packages. An app with no icon file falls back to the icon resource inside its
# own .exe, and failing that the panel draws its initials.
APPS = [
    ("YouTube Music", [
        _START_MENU + r"\*\YouTube Music.lnk",
        _START_MENU + r"\YouTube Music.lnk",
    ], [
        os.path.join(_ICONS, "youtube-music.png"),
        # Failing that, Chrome keeps a web app's icon beside the shortcut it
        # generated. The id comes from the app's start URL, so it is stable.
        r"%LOCALAPPDATA%\Google\Chrome\User Data\*\Web Applications"
        r"\_crx_cinhimbnkkaeohfgghhklpknlkffjgod\*.ico",
    ]),
    ("KodBox Entegrasyon", [
        r"%LOCALAPPDATA%\Programs\KodBox Entegrasyon\KodBox Entegrasyon.exe",
        _START_MENU + r"\KodBox Entegrasyon.lnk",
        _START_MENU + r"\*\KodBox Entegrasyon.lnk",
    ], [
        os.path.join(_ICONS, "kodbox.png"),
        # It ships no loose icon of its own, so the .exe resource is all the
        # fallback there is.
    ]),
    ("WhatsApp", [
        r"shell:AppsFolder\5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App",
    ], [
        os.path.join(_ICONS, "whatsapp.png"),
        r"appx:5319275A.WhatsAppDesktop\Assets\AppList.targetsize-96.png",
    ]),
]

# ---------------------------------------------------------------- text ------
# The panel draws with LVGL's built-in Montserrat faces, which carry ASCII plus
# a handful of symbols - no Latin Extended, no CJK, no emoji. Real track titles
# are full of all three, so fold everything down to ASCII here rather than
# shipping a multi-megabyte font. Turkish letters get named replacements first
# because NFKD does not decompose 'ı' or 'ş' usefully.
_TR_MAP = str.maketrans({
    "ı": "i", "İ": "I", "ş": "s", "Ş": "S", "ğ": "g", "Ğ": "G",
    "ç": "c", "Ç": "C", "ö": "o", "Ö": "O", "ü": "u", "Ü": "U",
    "â": "a", "Â": "A", "î": "i", "Î": "I", "û": "u", "Û": "U",
    "–": "-", "—": "-", "’": "'", "‘": "'", "“": '"', "”": '"', "…": "...",
})


def to_panel_text(value, limit):
    """Fold arbitrary Unicode down to something the panel font can draw."""
    if not value:
        return ""
    text = str(value).translate(_TR_MAP)
    # Strip accents from anything else Latin-ish (é -> e, ñ -> n).
    text = unicodedata.normalize("NFKD", text)
    text = "".join(c for c in text if not unicodedata.combining(c))
    # Drop whatever is still non-ASCII: emoji, flags, CJK, box drawing.
    text = "".join(c if 32 <= ord(c) < 127 else " " for c in text)
    text = " ".join(text.split())
    if len(text) > limit:
        text = text[: limit - 1].rstrip() + "~"
    return text


def find_apps():
    """(label, target, icon patterns) for the APPS entries that are installed.

    Resolved once at start-up and reported to the log, so a renamed shortcut
    reads as a line you can see rather than a menu button that does nothing
    when pressed.
    """
    found = []
    for name, patterns, icons in APPS:
        target = None
        for pattern in patterns:
            # A Store app is addressed through the shell namespace, not the
            # file system: there is nothing on disk to check.
            if pattern.startswith("shell:"):
                target = pattern
                break
            hits = sorted(glob.glob(os.path.expandvars(pattern)))
            if hits:
                target = hits[0]
                break
        if target is None:
            print(f"[uygulama] {name} bulunamadi, menuye konmadi", flush=True)
            continue
        found.append((to_panel_text(name, APP_NAME_MAX), target, icons))
        if len(found) >= APP_MAX:
            break
    return found


# asyncio only holds a weak reference to a bare task, so a chase that outlives
# the statement that started it needs somewhere to live.
_focus_tasks = set()


async def focus_after_launch(label, target):
    """Raise the app's window once it exists.

    Starting an app that is already running opens nothing - the launcher just
    signals the running copy - and Windows will not let a background process
    raise a window, so on screen nothing happens at all. Chasing the window
    here is what makes the menu button do something visible. It runs as its own
    task because the window can take a second or two to appear and the poll
    loop must keep feeding the panel meanwhile.
    """
    try:
        for _ in range(16):   # ~4 s, then give up quietly
            if appfocus.raise_window(label, target):
                return
            await asyncio.sleep(0.25)
        print(f"  -> {label} penceresi one alinamadi", flush=True)
    except Exception as exc:
        print(f"  -> {label} penceresi one alinamadi: {exc!r}", flush=True)


def load_app_icons(launchers):
    """One RGB565 icon per launcher, or None where there is nothing to draw."""
    pixels = []
    for label, target, icons in launchers:
        binary = target if target.lower().endswith((".exe", ".dll")) else None
        try:
            image = appicons.load(icons, binary, ICON_SIZE)
        except Exception as exc:                 # a bad icon must not stop the bridge
            print(f"[uygulama] {label} ikonu okunamadi: {exc!r}", flush=True)
            image = None
        if image is None:
            print(f"[uygulama] {label} ikonu yok, panel bas harfi cizecek", flush=True)
            pixels.append(None)
        else:
            pixels.append(rgb565a(image))
    return pixels


# Browser-hosted players report an opaque app id, e.g. YouTube Music installed
# as a Chrome PWA shows up as "Chrome._crx_cinhimbnkkghhklpknlkffjgod". The id
# is derived from the app's start URL, so it is stable and worth naming; every
# other "<browser>._crx_<hash>" falls back to just the browser name.
_CRX_NAMES = {
    "cinhimbnkkghhklpknlkffjgod": "YouTube Music",
}

_APP_NAMES = {
    "spotify": "Spotify",
    "chrome": "Chrome",
    "msedge": "Edge",
    "firefox": "Firefox",
    "vlc": "VLC",
    "zunemusic": "Groove",
    "mediaplayer": "Media Player",
    "brave": "Brave",
    "opera": "Opera",
    "foobar2000": "foobar2000",
    "aimp": "AIMP",
    "musicbee": "MusicBee",
}


def clean_source(app_id):
    """Turn a Windows app-user-model id into something worth showing.

    'Spotify.exe'                             -> 'Spotify'
    'Chrome._crx_cinhimbnkkghhklpknlkffjgod'  -> 'YouTube Music'
    'Microsoft.ZuneMusic_8we..!Microsoft.ZuneMusic' -> 'Groove'
    """
    if not app_id:
        return ""
    name = str(app_id)

    # Chrome/Edge PWAs and extensions: "<browser>._crx_<hash>".
    if "._crx_" in name:
        browser, _, crx = name.partition("._crx_")
        known = _CRX_NAMES.get(crx.strip().lower())
        if known:
            return to_panel_text(known, SOURCE_MAX)
        name = browser

    # UWP ids are "<package>!<entry point>"; the entry point is the readable half.
    if "!" in name:
        name = name.split("!")[-1]

    if name.lower().endswith(".exe"):
        name = name[: -len(".exe")]

    # Reverse-DNS style ids ("Microsoft.ZuneMusic") end with the app name, but a
    # plain name with a dot in it must not be chopped.
    if "." in name and " " not in name:
        name = name.split(".")[-1]

    return to_panel_text(_APP_NAMES.get(name.lower(), name), SOURCE_MAX)


# ------------------------------------------------------------- artwork ------
# Must match ART_SIZE / ART_BYTES in firmware/src/link.h.
ART_SIZE = 96
ART_BYTES = ART_SIZE * ART_SIZE * 2
# 768 raw bytes encode to exactly 1024 base64 characters, which is what the
# firmware's receive buffer is sized for.
ART_CHUNK_RAW = 768
# How long to keep watching the thumbnail after a track change; see run().
ART_SETTLE_S = 6.0


async def read_thumbnail(props):
    """Fetch the session's cover as PNG/JPEG bytes, or None."""
    ref = props.thumbnail
    if ref is None:
        return None
    try:
        stream = await ref.open_read_async()
        size = stream.size
        if not size:
            return None
        reader = DataReader(stream)
        await reader.load_async(size)
        buf = bytearray(size)
        reader.read_bytes(buf)
        return bytes(buf)
    except Exception:
        return None


def encode_artwork(raw):
    """PNG/JPEG bytes -> ART_SIZE square of RGB565, big-endian for LVGL.

    LVGL here is built with LV_COLOR_16_SWAP=1, so each pixel goes out high
    byte first; the display driver is told to read the buffer that way too.
    """
    from PIL import Image

    image = Image.open(io.BytesIO(raw)).convert("RGB")
    width, height = image.size
    side = min(width, height)
    # Covers are usually square already; centre-crop anything that is not, so a
    # wide video thumbnail keeps its subject instead of being squashed.
    left, top = (width - side) // 2, (height - side) // 2
    image = image.crop((left, top, left + side, top + side))
    image = image.resize((ART_SIZE, ART_SIZE), Image.LANCZOS)
    return rgb565(image)


def rgb565a(image):
    """An RGBA image -> RGB565 plus one alpha byte per pixel.

    LV_IMG_CF_TRUE_COLOR_ALPHA at 16-bit colour: two colour bytes then the
    alpha, in the same big-endian order the cover uses. Straight, not
    premultiplied - LVGL blends against whatever is behind the image.
    """
    rgba = image.convert("RGBA").tobytes()
    count = image.width * image.height
    out = bytearray(count * 3)
    for i in range(count):
        r, g, b, a = rgba[i * 4:i * 4 + 4]
        value = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out[i * 3] = (value >> 8) & 0xFF
        out[i * 3 + 1] = value & 0xFF
        out[i * 3 + 2] = a
    return bytes(out)


def rgb565(image):
    """An RGB image -> RGB565, high byte first.

    LVGL here is built with LV_COLOR_16_SWAP=1, so each pixel goes out big
    endian; the display driver is told to read the buffer that way too. Both
    the cover and the menu icons travel in this format.
    """
    rgb = image.tobytes()  # flat RGB triples, and not deprecated like getdata()
    count = image.width * image.height
    out = bytearray(count * 2)
    for i in range(count):
        r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
        value = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out[i * 2] = (value >> 8) & 0xFF
        out[i * 2 + 1] = value & 0xFF
    return bytes(out)


# --------------------------------------------------------- audio stack ------
# Everything Core Audio in one guarded import: without it the panel simply
# shows no volume and no device list, and the rest of the bridge still runs.
try:
    import comtypes
    from comtypes import COMMETHOD, GUID, IUnknown
    from ctypes import HRESULT, POINTER, c_int, c_longlong, c_void_p, c_wchar_p

    from pycaw.api.endpointvolume import IAudioEndpointVolume
    from pycaw.api.mmdeviceapi import IMMDeviceEnumerator
    from pycaw.constants import CLSID_MMDeviceEnumerator, EDataFlow, ERole
    from pycaw.utils import AudioDeviceState, AudioUtilities

    CLSID_PolicyConfigClient = GUID("{870af99c-171d-4f9e-af0d-e63df40c2bc9}")

    class IPolicyConfig(IUnknown):
        """Undocumented, and the only way to move Windows' default playback
        device - there is no public API for it, which is why every device
        switcher on Windows ends up here. Only SetDefaultEndpoint is ever
        called; the entries above it exist to line the vtable up.
        """

        _iid_ = GUID("{f8679f50-850a-41cf-9c72-430f290290c8}")
        _methods_ = (
            COMMETHOD([], HRESULT, "GetMixFormat",
                      (["in"], c_wchar_p, "d"), (["out"], POINTER(c_void_p), "f")),
            COMMETHOD([], HRESULT, "GetDeviceFormat",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "n"),
                      (["out"], POINTER(c_void_p), "f")),
            COMMETHOD([], HRESULT, "ResetDeviceFormat", (["in"], c_wchar_p, "d")),
            COMMETHOD([], HRESULT, "SetDeviceFormat",
                      (["in"], c_wchar_p, "d"), (["in"], c_void_p, "a"),
                      (["in"], c_void_p, "b")),
            COMMETHOD([], HRESULT, "GetProcessingPeriod",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "n"),
                      (["out"], POINTER(c_longlong), "a"),
                      (["out"], POINTER(c_longlong), "b")),
            COMMETHOD([], HRESULT, "SetProcessingPeriod",
                      (["in"], c_wchar_p, "d"), (["in"], POINTER(c_longlong), "p")),
            COMMETHOD([], HRESULT, "GetShareMode",
                      (["in"], c_wchar_p, "d"), (["out"], POINTER(c_void_p), "m")),
            COMMETHOD([], HRESULT, "SetShareMode",
                      (["in"], c_wchar_p, "d"), (["in"], c_void_p, "m")),
            COMMETHOD([], HRESULT, "GetPropertyValue",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "f"),
                      (["in"], c_void_p, "k"), (["out"], POINTER(c_void_p), "v")),
            COMMETHOD([], HRESULT, "SetPropertyValue",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "f"),
                      (["in"], c_void_p, "k"), (["in"], c_void_p, "v")),
            COMMETHOD([], HRESULT, "SetDefaultEndpoint",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "role")),
            COMMETHOD([], HRESULT, "SetEndpointVisibility",
                      (["in"], c_wchar_p, "d"), (["in"], c_int, "v")),
        )

    AUDIO_OK = True
except Exception as exc:  # depends on what is installed on the machine
    AUDIO_OK = False
    print(f"[ses] kontrol yok ({exc.__class__.__name__}); "
          f"'pip install pycaw comtypes' ile etkinlesir", flush=True)


# Endpoint names read "Hoparlor (Realtek(R) Audio)": the useful half is inside
# the brackets, and the panel button is only DEV_NAME_MAX wide.
def short_device_name(name):
    text = str(name or "")
    start, end = text.find("("), text.rfind(")")
    if 0 <= start < end:
        text = text[start + 1:end]
    return to_panel_text(text, DEV_NAME_MAX)


class AudioDevices:
    """The machine's playback devices, and which one Windows plays through.

    The default endpoint is re-resolved on every call rather than captured at
    startup, because it moves underneath us: connecting Bluetooth headphones
    makes them the default and leaves a captured handle pointing at the
    speakers. Calls on that stale handle still *succeed* - they just read and
    write a level nobody can hear, so the panel's slider silently stops
    matching what is actually playing. Re-resolving costs ~1.6 ms, measured,
    against a 2.5 Hz poll.
    """

    def __init__(self):
        self._enum = None
        self._policy = None
        self._endpoint = None
        self._device_id = None
        self._last_level = 0
        self.pending = 0
        if not AUDIO_OK:
            return
        try:
            self._enum = comtypes.CoCreateInstance(
                CLSID_MMDeviceEnumerator, IMMDeviceEnumerator,
                comtypes.CLSCTX_INPROC_SERVER)
        except Exception as exc:
            print(f"[ses] cihaz sayaci acilamadi: {exc!r}", flush=True)

    @property
    def available(self):
        return self._enum is not None

    # ---- the device Windows is using --------------------------------------
    def default_id(self):
        """Id of the current default playback device, or None."""
        if self._enum is None:
            return None
        try:
            device = self._enum.GetDefaultAudioEndpoint(
                EDataFlow.eRender.value, ERole.eMultimedia.value)
            return device.GetId()
        except Exception:
            # No playback device at all - true for a moment while Windows
            # hands over between them, and all the time on a silent machine.
            return None

    def _forget(self):
        self._endpoint = None
        self._device_id = None

    def _volume_endpoint(self):
        device_id = self.default_id()
        if device_id is None:
            return None
        if device_id == self._device_id and self._endpoint is not None:
            return self._endpoint
        try:
            device = self._enum.GetDefaultAudioEndpoint(
                EDataFlow.eRender.value, ERole.eMultimedia.value)
            iface = device.Activate(IAudioEndpointVolume._iid_,
                                    comtypes.CLSCTX_ALL, None)
            self._endpoint = iface.QueryInterface(IAudioEndpointVolume)
        except Exception as exc:
            print(f"[ses] cikis acilamadi: {exc!r}", flush=True)
            self._forget()
            return None
        self._device_id = device_id
        print(f"[ses] cikis: {self.active_name()}", flush=True)
        return self._endpoint

    def active_name(self):
        device_id = self.default_id()
        for entry in self.list():
            if entry["id"] == device_id:
                return entry["name"]
        return ""

    # ---- master volume -----------------------------------------------------
    def get(self):
        endpoint = self._volume_endpoint()
        if endpoint is None:
            return self._last_level  # hold the reading over a device handover
        try:
            self._last_level = 0 if endpoint.GetMute() else int(
                round(endpoint.GetMasterVolumeLevelScalar() * 100))
        except Exception:
            self._forget()
        return self._last_level

    def set(self, percent):
        endpoint = self._volume_endpoint()
        if endpoint is None:
            return False
        try:
            level = max(0, min(100, int(percent))) / 100.0
            # Moving the slider off zero should also lift a mute, otherwise the
            # panel would show volume with nothing audible.
            if level > 0 and endpoint.GetMute():
                endpoint.SetMute(0, None)
            endpoint.SetMasterVolumeLevelScalar(level, None)
            return True
        except Exception:
            self._forget()
            return False

    # ---- the list the system page draws ------------------------------------
    def list(self):
        """Active playback endpoints, in the enumerator's own order so the
        indices the panel sends back stay meaningful between frames."""
        if self._enum is None:
            return []
        devices = []
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")  # unreadable device properties
                for device in AudioUtilities.GetAllDevices():
                    if device.state != AudioDeviceState.Active:
                        continue
                    # Render endpoints only; captures share the id namespace
                    # and would otherwise put microphones on the panel.
                    if not str(device.id).startswith("{0.0.0."):
                        continue
                    devices.append({"id": device.id,
                                    "name": short_device_name(device.FriendlyName)})
        except Exception as exc:
            print(f"[ses] cihazlar listelenemedi: {exc!r}", flush=True)
        return devices[:DEV_MAX]

    def switch(self, device_id):
        """Make `device_id` the default. All three roles, or Windows keeps
        playing media through the old one."""
        if not AUDIO_OK or self._enum is None:
            return False
        try:
            if self._policy is None:
                self._policy = comtypes.CoCreateInstance(
                    CLSID_PolicyConfigClient, IPolicyConfig, comtypes.CLSCTX_ALL)
            for role in (0, 1, 2):  # eConsole, eMultimedia, eCommunications
                self._policy.SetDefaultEndpoint(device_id, role)
            self._forget()  # the cached volume endpoint is now the wrong device
            return True
        except Exception as exc:
            print(f"[ses] cikis degistirilemedi: {exc!r}", flush=True)
            self._policy = None
            return False


# ------------------------------------------------------------- headset ------
# The percentage Windows Settings shows for a Bluetooth device.
BT_BATTERY_KEY = "{104EA319-6EE2-4701-BD47-8DDBF425BBE5} 2"


class Headset:
    """Charge of the Bluetooth headset you are actually listening on.

    Windows publishes exactly one number per device - the level the headset
    reports over the hands-free profile. Per-earbud and case levels are not
    exposed by any Windows API; they ride vendor-private protocols that only
    the manufacturer's own app speaks, so this is one figure, not three.

    The query enumerates every device node and costs ~150 ms (measured), which
    is far too slow for the frame loop, hence the cache. It also answers for
    unplugged devices, so the reading is matched against the endpoint that is
    currently the default - otherwise a headset left in its case last week
    would report a cheerful 100%.
    """

    def __init__(self, every_s=10.0):
        self._every = every_s
        self._next = 0.0
        self.percent = -1
        self.name = ""

    def invalidate(self):
        """Force the next sample() to re-read - the headset just changed."""
        self._next = 0.0

    async def sample(self, output_name):
        if time.monotonic() < self._next:
            return self.percent
        self._next = time.monotonic() + self._every

        percent, name = -1, ""
        try:
            found = await DeviceInformation.find_all_async_with_kind_aqs_filter_and_additional_properties(
                "", [BT_BATTERY_KEY], DeviceInformationKind.DEVICE)
            # "Redmi Buds 6 Lite Hands-Free AG" belongs to the endpoint named
            # "Kulakliklar (Redmi Buds 6 Lite)": match on the shared prefix.
            wanted = (output_name or "").strip().lower()
            for device in found:
                raw = device.properties.get(BT_BATTERY_KEY)
                if raw is None:
                    continue
                value = IPropertyValue._from(raw)
                if value.type != PropertyType.UINT8:
                    continue
                # Windows names the node "<device> Hands-Free AG"; the panel
                # has room for the device, not the Bluetooth profile.
                label = str(device.name or "")
                for suffix in (" Hands-Free AG", " Hands-Free", " Stereo", " AG"):
                    if label.endswith(suffix):
                        label = label[: -len(suffix)]
                        break
                label = to_panel_text(label, DEV_NAME_MAX)
                if wanted and not label.lower().startswith(wanted[:12]):
                    continue
                percent, name = value.get_uint8(), label
                break
        except Exception:
            pass  # no Bluetooth stack, or the device vanished mid-query

        if percent != self.percent:
            print(f"[kulaklik] {percent}% {name}" if percent >= 0
                  else "[kulaklik] pil bildiren cihaz yok", flush=True)
        self.percent, self.name = percent, name
        return percent


# --------------------------------------------------------------- stats ------
class Stats:
    """CPU, memory and total network throughput, for the system page."""

    def __init__(self):
        self.available = False
        try:
            import psutil
            self._ps = psutil
            self._ps.cpu_percent(None)  # first call primes the counter
            self._net = self._ps.net_io_counters()
            self._at = time.monotonic()
            self.available = True
        except Exception as exc:
            print(f"[durum] PC olculemiyor ({exc.__class__.__name__}); "
                  f"'pip install psutil' ile etkinlesir", flush=True)

    def sample(self):
        """(cpu %, ram %, KB/s) - all -1/0 when psutil is missing."""
        if not self.available:
            return -1, -1, 0
        try:
            cpu = int(round(self._ps.cpu_percent(None)))
            ram = int(round(self._ps.virtual_memory().percent))
            now = self._ps.net_io_counters()
            at = time.monotonic()
            span = max(1e-3, at - self._at)
            moved = ((now.bytes_sent - self._net.bytes_sent) +
                     (now.bytes_recv - self._net.bytes_recv))
            self._net, self._at = now, at
            return cpu, ram, max(0, int(moved / span / 1024))
        except Exception:
            self.available = False
            return -1, -1, 0


# ---------------------------------------------------------------- clock -----
# LVGL's Montserrat has no Turkish letters, so these are pre-folded to ASCII.
_MONTHS = ("Ocak", "Subat", "Mart", "Nisan", "Mayis", "Haziran",
           "Temmuz", "Agustos", "Eylul", "Ekim", "Kasim", "Aralik")
_DAYS = ("Pazartesi", "Sali", "Carsamba", "Persembe", "Cuma",
         "Cumartesi", "Pazar")


def clock_and_date():
    now = datetime.now()
    return (now.strftime("%H:%M"),
            f"{now.day} {_MONTHS[now.month - 1]} {_DAYS[now.weekday()]}")


# ------------------------------------------------------------- desktop ------
class Desktop:
    """Thin wrapper over the Windows media session manager."""

    def __init__(self):
        self._mgr = None
        self.last_props = None
        # A pinned app id, or None to follow whatever Windows calls current.
        # Pinning is by id rather than by list position because the session
        # list reorders itself as apps come and go.
        self.lock_id = None
        self.current_id = None
        self._listed_ids = []

    async def _manager(self):
        if self._mgr is None:
            self._mgr = await MediaManager.request_async()
        return self._mgr

    async def sessions(self):
        """Every app currently registered with SMTC, as (id, display name).

        Windows hands the panel whichever session it considers current, and
        that flips to any app that so much as holds a paused video in a
        background tab - which is what makes a pinned source worth having.
        """
        try:
            mgr = await self._manager()
            found = list(mgr.get_sessions())
        except Exception:
            self._mgr = None
            return []
        try:
            current = mgr.get_current_session()
            self.current_id = current.source_app_user_model_id if current else None
        except Exception:
            self.current_id = None

        listed = []
        for session in found[:DEV_MAX]:
            try:
                app_id = session.source_app_user_model_id
            except Exception:
                continue
            listed.append((app_id, to_panel_text(clean_source(app_id), DEV_NAME_MAX)))
        self._listed_ids = [app_id for app_id, _ in listed]
        return listed

    def current_index(self):
        """Where the session Windows calls current sits in that list."""
        try:
            return self._listed_ids.index(self.current_id)
        except (ValueError, AttributeError):
            return -1

    def lock_index(self):
        """Where the pin sits in the list last handed out, or -1 for none."""
        if self.lock_id is None:
            return -1
        try:
            return self._listed_ids.index(self.lock_id)
        except ValueError:
            return -1

    def set_lock(self, index):
        """Pin the session at `index` of the list last sent; -1 unpins."""
        if index is None or index < 0 or index >= len(self._listed_ids):
            self.lock_id = None
            return "oto"
        self.lock_id = self._listed_ids[index]
        return clean_source(self.lock_id)

    def _pick(self, mgr):
        """The session the panel should be showing and driving."""
        if self.lock_id is None:
            return mgr.get_current_session()
        for session in mgr.get_sessions():
            try:
                if session.source_app_user_model_id == self.lock_id:
                    return session
            except Exception:
                continue
        # Pinned app is gone. Report idle rather than silently driving some
        # other app - the panel shows the pin, so it must mean what it says.
        return None

    async def snapshot(self, volume=0):
        """Current playback state as the frame the panel expects."""
        frame = {
            "t": "np", "title": "", "artist": "", "src": "",
            "playing": False, "pos": 0, "dur": 0, "has": False,
            "vol": volume, "seek": False,
        }
        try:
            mgr = await self._manager()
            session = self._pick(mgr)
        except Exception:
            self._mgr = None  # manager died with the session host; rebuild it
            return frame

        if session is None:
            return frame

        try:
            props = await session.try_get_media_properties_async()
            playback = session.get_playback_info()
            timeline = session.get_timeline_properties()

            duration = timeline.end_time - timeline.start_time
            position = timeline.position - timeline.start_time
            playing = playback.playback_status == PlaybackStatus.PLAYING

            # Browser-hosted players (Chrome, and therefore YouTube Music) only
            # republish `position` when the playback state changes - polling it
            # returns the same stale value forever, which would peg the panel's
            # clock and progress bar at whatever it was when the track started.
            # `last_updated_time` says when the value was sampled, so advance it
            # ourselves while playing. Apps that do keep position fresh are
            # unaffected: their last_updated_time moves with it.
            stamped = getattr(timeline, "last_updated_time", None)
            if playing and stamped is not None:
                try:
                    drift = datetime.now(timezone.utc) - stamped
                    if timedelta(0) <= drift <= timedelta(hours=6):
                        position += drift
                except (TypeError, ValueError, OverflowError):
                    pass  # unusable stamp - fall back to the raw position

            if duration > timedelta(0) and position > duration:
                position = duration

            frame["title"] = to_panel_text(props.title, TITLE_MAX) or "(basliksiz)"
            frame["artist"] = to_panel_text(props.artist, ARTIST_MAX)
            frame["src"] = clean_source(session.source_app_user_model_id)
            frame["playing"] = playing
            frame["pos"] = max(0, int(position.total_seconds() * 1000))
            frame["dur"] = max(0, int(duration.total_seconds() * 1000))
            frame["has"] = True
            frame["seek"] = bool(playback.controls.is_playback_position_enabled)
            self.last_props = props
        except Exception:
            return frame

        return frame

    async def command(self, msg):
        """Apply one panel command. Returns True if the session accepted it."""
        name = str(msg.get("c", ""))
        try:
            mgr = await self._manager()
            session = self._pick(mgr)
            if session is None:
                return False
            if name == "toggle":
                return await session.try_toggle_play_pause_async()
            if name == "next":
                return await session.try_skip_next_async()
            if name == "prev":
                return await session.try_skip_previous_async()
            if name == "seek":
                # The API takes an absolute timeline value in 100 ns ticks, and
                # the timeline need not start at zero, so re-add start_time.
                start = session.get_timeline_properties().start_time
                target = timedelta(milliseconds=int(msg.get("ms", 0))) + start
                ticks = int(target.total_seconds() * 10_000_000)
                return await session.try_change_playback_position_async(ticks)
        except Exception:
            self._mgr = None
        return False


# ---------------------------------------------------------------- link ------
def find_panel_port():
    """Prefer an Espressif USB Serial/JTAG device; fall back to any USB serial."""
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        if p.vid == ESPRESSIF_VID:
            return p.device
    for p in ports:
        if p.vid is not None:
            return p.device
    return None


class PanelLink:
    """Line-oriented serial link with transparent reconnect."""

    def __init__(self, port):
        self.port = port
        self.ser = None
        self.reopened = False
        self._rx = bytearray()
        self._next_try = 0.0
        self._last_wait = None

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
            self._rx.clear()
            self.reopened = True  # a fresh panel has no artwork yet
            self._last_wait = None
            print(f"[baglandi] {port}", flush=True)
            return True
        except Exception as exc:
            message = f"[bekleniyor] {port}: {exc}"
            if message != self._last_wait:
                self._last_wait = message
                print(message, flush=True)
            return False

    def _drop(self, why):
        if self.ser is not None:
            try:
                self.ser.close()
            except Exception:
                pass
        self.ser = None
        print(f"[koptu] {why}", flush=True)

    def send(self, obj):
        if self.ser is None:
            return
        try:
            self.ser.write((json.dumps(obj, ensure_ascii=True) + "\n").encode("ascii"))
        except Exception as exc:
            self._drop(str(exc))

    async def send_artwork(self, pixels):
        """Push one cover, split into chunks the panel can buffer. None clears."""
        if pixels is None:
            self.send({"t": "art", "n": 0})
            return
        chunks = [pixels[i:i + ART_CHUNK_RAW]
                  for i in range(0, len(pixels), ART_CHUNK_RAW)]
        for index, chunk in enumerate(chunks):
            self.send({
                "t": "art", "i": index, "n": len(chunks),
                "d": base64.b64encode(chunk).decode("ascii"),
            })
            # The panel drains its receive queue from the LVGL loop, roughly
            # every 5-10 ms. Firing all 14 KB at once would outrun it however
            # big the queue is, so hand over one chunk per loop turn.
            await asyncio.sleep(0.012)

    async def send_icon(self, index, pixels):
        """Push one menu icon. None means this app has no logo to draw."""
        if pixels is None:
            self.send({"t": "icon", "a": index, "n": 0})
            return
        chunks = [pixels[i:i + ART_CHUNK_RAW]
                  for i in range(0, len(pixels), ART_CHUNK_RAW)]
        for chunk_index, chunk in enumerate(chunks):
            self.send({
                "t": "icon", "a": index, "i": chunk_index, "n": len(chunks),
                "d": base64.b64encode(chunk).decode("ascii"),
            })
            await asyncio.sleep(0.012)  # same pacing as the cover; see send_artwork

    def read_commands(self):
        """Return command messages sent by the panel; echo its debug lines."""
        if self.ser is None:
            return []
        try:
            waiting = self.ser.in_waiting
            if waiting:
                self._rx.extend(self.ser.read(waiting))
        except Exception as exc:
            self._drop(str(exc))
            return []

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
                msg = json.loads(line)
            except ValueError:
                continue
            if isinstance(msg, dict) and "c" in msg:
                commands.append(msg)
        return commands


# ------------------------------------------------------- service plumbing ---
LOG_MAX_BYTES = 1_000_000
MUTEX_NAME = "SidebandBridgeSingleInstance"


class _Timestamped:
    """Prefix every log line with a clock, so a long-running log stays readable."""

    def __init__(self, stream):
        self._stream = stream
        self._at_line_start = True

    def write(self, text):
        for part in text.splitlines(keepends=True):
            if self._at_line_start and part.strip():
                self._stream.write(time.strftime("%H:%M:%S "))
            self._stream.write(part)
            self._at_line_start = part.endswith("\n")
        return len(text)

    def flush(self):
        self._stream.flush()


def start_logging(path):
    """Send output to `path`. Started windowless, there is nowhere else for it."""
    try:
        if os.path.exists(path) and os.path.getsize(path) > LOG_MAX_BYTES:
            os.replace(path, path + ".old")  # keep one generation, discard the rest
    except OSError:
        pass
    handle = open(path, "a", encoding="utf-8", buffering=1)
    sys.stdout = _Timestamped(handle)
    sys.stderr = sys.stdout
    print(f"--- baslatildi {time.strftime('%Y-%m-%d %H:%M:%S')} ---")


def claim_single_instance():
    """False if another bridge already runs: two would fight over the port."""
    try:
        kernel32 = ctypes.windll.kernel32
        kernel32.CreateMutexW(None, False, MUTEX_NAME)
        return kernel32.GetLastError() != 183  # ERROR_ALREADY_EXISTS
    except Exception:
        return True  # no mutex support - better to run than to refuse


# ---------------------------------------------------------------- main ------
async def run(port):
    link = PanelLink(port)
    desktop = Desktop()
    audio = AudioDevices()
    headset = Headset()
    stats = Stats()

    last_shown = None
    last_art_key = None
    last_art_hash = None
    art_settle_until = 0.0
    vol_echo_until = 0.0
    sys_at = 0.0
    lists_at = 0.0
    last_outs = None
    last_srcs = None
    last_apps = None
    outputs = []

    launchers = find_apps()
    if launchers:
        print("[uygulama] " + ", ".join(label for label, _, _ in launchers), flush=True)
    # Decoding three PNGs costs a few tens of milliseconds and the results
    # never change while the bridge runs, so pay for it once here rather than
    # on every panel reconnect.
    icons = load_app_icons(launchers)
    icons_pending = True

    print("Sideband koprusu calisiyor. Durdurmak icin Ctrl+C.", flush=True)
    while True:
        if not link.ensure_open():
            await asyncio.sleep(0.2)
            continue

        if link.reopened:
            # A fresh panel has lost the icons along with everything else.
            # link.reopened itself is cleared by the artwork block below.
            icons_pending = True
            lists_at = 0.0

        for msg in link.read_commands():
            name = str(msg.get("c", ""))

            if name == "vol":
                wanted = int(msg.get("v", 0))
                ok = audio.set(wanted)
                # The endpoint needs a moment to report the new level; echo the
                # requested value until then so the panel's slider is not tugged
                # back to the old one mid-drag.
                if ok:
                    vol_echo_until = time.monotonic() + 0.8
                    audio.pending = wanted
                print(f"  -> ses {wanted}% {'tamam' if ok else 'YOK'}", flush=True)
                continue

            if name == "out":
                index = int(msg.get("i", -1))
                ok = False
                if 0 <= index < len(outputs):
                    ok = audio.switch(outputs[index]["id"])
                    if ok:
                        # The new device has its own level and its own battery;
                        # both are stale now, so let the next pass re-read them.
                        headset.invalidate()
                        lists_at = 0.0
                        print(f"  -> cikis: {outputs[index]['name']}", flush=True)
                if not ok:
                    print(f"  -> cikis {index} REDDEDILDI", flush=True)
                continue

            if name == "src":
                index = int(msg.get("i", -1))
                who = desktop.set_lock(index)
                lists_at = 0.0
                print(f"  -> kaynak: {who}", flush=True)
                continue

            if name == "app":
                index = int(msg.get("i", -1))
                if not 0 <= index < len(launchers):
                    print(f"  -> uygulama {index} yok", flush=True)
                    continue
                label, target, _ = launchers[index]
                # ShellExecute: returns as soon as the shell has taken the
                # request, so this never stalls the poll loop, and a shortcut
                # launches exactly as it would from the Start menu.
                appfocus.allow_foreground()
                try:
                    os.startfile(target)
                except OSError as exc:
                    print(f"  -> uygulama {label} ACILMADI: {exc!r}", flush=True)
                    continue
                print(f"  -> uygulama: {label}", flush=True)
                task = asyncio.create_task(focus_after_launch(label, target))
                _focus_tasks.add(task)
                task.add_done_callback(_focus_tasks.discard)
                continue

            ok = await desktop.command(msg)
            detail = f" {msg['ms'] // 1000}s" if name == "seek" and "ms" in msg else ""
            print(f"  -> {name}{detail} {'tamam' if ok else 'REDDEDILDI'}", flush=True)

        level = audio.pending if time.monotonic() < vol_echo_until else audio.get()
        frame = await desktop.snapshot(volume=level)
        link.send(frame)

        # Cover art costs a PNG decode and ~18 KB on the wire, so it only moves
        # when the track does - or when a reconnected panel has lost it.
        art_key = (frame["has"], frame["title"], frame["artist"])
        track_changed = art_key != last_art_key or link.reopened
        if track_changed:
            last_art_key = art_key
            link.reopened = False
            # Chrome republishes the title a beat before it has fetched the new
            # cover: read the thumbnail at this instant and it still hands back
            # the *previous* track's image, settling one to two seconds later
            # and sometimes via an intermediate frame (measured). Sending once
            # here would leave the stale cover on the panel until the next
            # manual skip - which is exactly why skipping by hand looked fine:
            # the session flaps browser -> player and sends a second time. So
            # keep watching the bytes for a few seconds after every change.
            art_settle_until = time.monotonic() + ART_SETTLE_S

        if track_changed or time.monotonic() < art_settle_until:
            raw = None
            if frame["has"] and desktop.last_props is not None:
                raw = await read_thumbnail(desktop.last_props)
            digest = hashlib.sha1(raw).digest() if raw else None
            # Mid-window a failed read is transient, so keep whatever the panel
            # is already showing instead of blanking it.
            if track_changed or (digest is not None and digest != last_art_hash):
                last_art_hash = digest
                pixels = None
                if raw:
                    try:
                        pixels = encode_artwork(raw)
                    except Exception as exc:
                        print(f"  [kapak] cozulemedi: {exc}", flush=True)
                await link.send_artwork(pixels)
                print(f"  [kapak] {'gonderildi' if pixels else 'yok'}"
                      f"{'' if track_changed else ' (guncel)'}", flush=True)

        # ---- system page -----------------------------------------------------
        now = time.monotonic()
        if now >= sys_at:
            sys_at = now + SYS_S
            cpu, ram, kbs = stats.sample()
            clock, date = clock_and_date()
            charge = await headset.sample(audio.active_name())
            link.send({"t": "sys", "clk": clock, "date": date,
                       "cpu": cpu, "ram": ram, "net": kbs,
                       "batt": charge, "bname": headset.name})

        # The two lists barely ever move, so they are re-read on a slow beat
        # and only put on the wire when they actually differ.
        if now >= lists_at:
            lists_at = now + LISTS_S

            outputs = audio.list()
            active_id = audio.default_id()
            active = next((n for n, d in enumerate(outputs)
                           if d["id"] == active_id), -1)
            outs = {"t": "outs", "a": active, "d": [d["name"] for d in outputs]}
            if outs != last_outs:
                last_outs = outs
                link.send(outs)

            listed = await desktop.sessions()
            srcs = {"t": "srcs", "a": desktop.current_index(),
                    "lock": desktop.lock_index(),
                    "d": [name for _, name in listed]}
            if srcs != last_srcs:
                last_srcs = srcs
                link.send(srcs)

            apps = {"t": "apps", "d": [label for label, _, _ in launchers]}
            if apps != last_apps or icons_pending:
                last_apps = apps
                link.send(apps)
                # Names first, then the logos that replace them on screen.
                for index, pixels in enumerate(icons):
                    await link.send_icon(index, pixels)
                icons_pending = False

        # Only narrate real changes; the frame itself goes out 2.5x a second.
        shown = (frame["has"], frame["title"], frame["artist"], frame["playing"], frame["src"])
        if shown != last_shown:
            last_shown = shown
            if frame["has"]:
                state = "caliyor" if frame["playing"] else "durakladi"
                who = f" - {frame['artist']}" if frame["artist"] else ""
                print(f"[{frame['src']}] {state}: {frame['title']}{who}", flush=True)
            else:
                print("[bos] calan bir sey yok", flush=True)

        await asyncio.sleep(POLL_S)


def main():
    ap = argparse.ArgumentParser(description="Sideband desktop bridge")
    ap.add_argument("--port", help="Panel serial port, e.g. COM11 (default: auto-detect)")
    ap.add_argument("--list", action="store_true", help="List serial ports and exit")
    ap.add_argument("--log", help="Append output to this file instead of the console")
    args = ap.parse_args()

    if args.log:
        start_logging(args.log)
    elif sys.stdout is not None:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")

    if args.list:
        for p in serial.tools.list_ports.comports():
            vid = f"{p.vid:04X}" if p.vid is not None else "----"
            mark = "  <-- panel?" if p.vid == ESPRESSIF_VID else ""
            print(f"{p.device:8}  VID:{vid}  {p.description}{mark}")
        return

    if not claim_single_instance():
        print("Zaten calisan bir kopru var; bu kopya kapaniyor.")
        return

    # Started at logon, this process has to outlive its own bugs: log the fault
    # and come back rather than leaving the panel dark until someone notices.
    while True:
        try:
            asyncio.run(run(args.port))
        except KeyboardInterrupt:
            print("kapatildi")
            return
        except Exception as exc:
            print(f"[hata] {exc!r} - 5 sn sonra yeniden deneniyor")
            time.sleep(5)


if __name__ == "__main__":
    main()
