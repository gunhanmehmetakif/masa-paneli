"""
wificreds.py - the Wi-Fi networks Windows has saved, with their passwords.

Sent to the panel as candidates so it never has to be typed on a 480x272 touch
screen. The panel picks; see firmware/src/wifi_store.h for why that side has to
be the one deciding.

Measured on this machine, because the obvious calls do not all work:

  - `netsh wlan show profiles` and `netsh wlan show profile name=X key=clear`
    both work as a normal user. The password really does come back in the
    clear without elevation.
  - `netsh wlan show interfaces` and any network scan do NOT: they want
    Location permission and elevation, and fail with error 5. So the connected
    network's name has to come from Get-NetConnectionProfile instead.
  - That name can carry a disambiguating suffix Windows adds when several
    profiles share a name - "GUNHAN-6G 4" for the profile "GUNHAN-6G". The
    suffix has to be stripped before the profile lookup will match.

Passwords are handled but never logged. The bridge writes bridge.log in the
clear, and a Wi-Fi password does not belong in a file like that.
"""
import locale
import re
import subprocess

# The panel keeps eight. Sending more just wastes a message.
MAX_CANDIDATES = 8

# 5 and 6 GHz networks are not worth sending: the panel's radio is 2.4 GHz only
# and cannot see them. This is a naming convention, not a guarantee, so it only
# deprioritises - a mislabelled network still gets sent, just last.
_HIGH_BAND = re.compile(r"(^|[-_ ])(5\s?g|5ghz|6g|6ghz)([-_ ]|$)", re.IGNORECASE)
_LOW_BAND = re.compile(r"(^|[-_ ])(2[.,]4\s?g|2[.,]4ghz|2g)([-_ ]|$)", re.IGNORECASE)

# Band suffix on the end of an SSID, so "GUNHAN-6G" and "GUNHAN-2.4G" can be
# recognised as the same router. That pairing is the whole reason this file
# ranks at all: the PC sits on the 6 GHz half of a router the panel can only
# reach on the 2.4 GHz half, and the two halves are one LAN.
_BAND_SUFFIX = re.compile(r"[-_ ]*(2[.,]4|5|6)\s?g(hz)?$", re.IGNORECASE)


def _base(name):
    """An SSID with its band label removed, for matching the other band."""
    return _BAND_SUFFIX.sub("", name).strip(" -_").lower()

_KEY_LINE = re.compile(r"^\s*(Key Content|Anahtar .+?)\s*:\s*(.+?)\s*$")
_PROFILE_LINE = re.compile(r"^\s*(?:All User Profile|T[^:]*Kullan[^:]*)\s*:\s*(.+?)\s*$")


def _run(args):
    """Run a console command and decode it the way the console encodes it."""
    try:
        raw = subprocess.run(args, capture_output=True, timeout=10).stdout
    except Exception:
        return ""
    for encoding in (locale.getpreferredencoding(False), "utf-8", "cp857"):
        try:
            return raw.decode(encoding)
        except Exception:
            continue
    return raw.decode("utf-8", "replace")


def _profiles():
    names = []
    for line in _run(["netsh", "wlan", "show", "profiles"]).splitlines():
        found = _PROFILE_LINE.match(line)
        if found:
            names.append(found.group(1))
    return names


def _password(name):
    text = _run(["netsh", "wlan", "show", "profile", f"name={name}", "key=clear"])
    for line in text.splitlines():
        found = _KEY_LINE.match(line)
        if found:
            return found.group(2)
    return None


def connected_ssid():
    """The network this PC is on, or None. Not necessarily one the panel can
    reach - it is only used to try that network first."""
    text = _run([
        "powershell", "-NoProfile", "-Command",
        "(Get-NetConnectionProfile | Where-Object InterfaceAlias -like 'Wi-Fi*')"
        ".Name",
    ]).strip()
    if not text:
        return None
    name = text.splitlines()[0].strip()
    # Windows appends " 2", " 4" and so on when profiles share a name; the
    # WLAN profile itself is the bare name.
    return re.sub(r"\s+\d+$", "", name)


def candidates(limit=MAX_CANDIDATES):
    """[(ssid, password)] worth offering the panel, best guess first.

    Ordered so the panel's best chance comes first: this PC's own network, then
    the other band of the same router, then anything named like 2.4 GHz, then
    the rest, with 5/6 GHz names last because the panel cannot see them.

    Networks whose password cannot be read are skipped - sending an SSID with
    no key would just make the panel fail to associate for a reason nobody
    could see.
    """
    here = connected_ssid()
    names = _profiles()
    here_base = _base(here) if here else None

    def rank(name):
        high = bool(_HIGH_BAND.search(name))
        if here and name == here:
            return 0
        if here_base and _base(name) == here_base and not high:
            return 1          # the same router, on a band the panel can use
        if _LOW_BAND.search(name):
            return 2
        if not high:
            return 3
        return 4

    found = []
    for name in sorted(names, key=rank):
        if len(found) >= limit:
            break
        key = _password(name)
        if key:
            found.append((name, key))
    return found
