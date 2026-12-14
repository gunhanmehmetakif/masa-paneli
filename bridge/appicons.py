"""Windows app icons, resolved to pixels the panel can draw.

An icon can live in three places on this machine, so the resolver knows three
tricks and stops at the first that works:

  * a plain file - a PNG or ICO somewhere under the user profile
  * an MSIX/Store package asset, which is behind an ACL that forbids listing
    C:\\Program Files\\WindowsApps, so the package folder comes from the
    registry instead of a glob
  * the icon resource inside a PE, for a program that ships no loose icon

Every ctypes call below declares argtypes and restype. On 64-bit Windows the
handles are 64-bit while ctypes defaults to C int, and an undeclared call
silently truncates whatever the loader handed back.
"""
import ctypes
import glob
import os
import winreg
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)


class ICONINFO(ctypes.Structure):
    _fields_ = [("fIcon", wintypes.BOOL),
                ("xHotspot", wintypes.DWORD),
                ("yHotspot", wintypes.DWORD),
                ("hbmMask", wintypes.HBITMAP),
                ("hbmColor", wintypes.HBITMAP)]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD),
                ("biWidth", wintypes.LONG),
                ("biHeight", wintypes.LONG),
                ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD),
                ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD),
                ("biXPelsPerMeter", wintypes.LONG),
                ("biYPelsPerMeter", wintypes.LONG),
                ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD)]


class BITMAPINFO(ctypes.Structure):
    _fields_ = [("bmiHeader", BITMAPINFOHEADER),
                ("bmiColors", wintypes.DWORD * 3)]


user32.PrivateExtractIconsW.argtypes = [
    wintypes.LPCWSTR, ctypes.c_int, ctypes.c_int, ctypes.c_int,
    ctypes.POINTER(wintypes.HICON), ctypes.POINTER(wintypes.UINT),
    wintypes.UINT, wintypes.UINT]
user32.PrivateExtractIconsW.restype = wintypes.UINT
user32.GetIconInfo.argtypes = [wintypes.HICON, ctypes.POINTER(ICONINFO)]
user32.GetIconInfo.restype = wintypes.BOOL
user32.DestroyIcon.argtypes = [wintypes.HICON]
user32.DestroyIcon.restype = wintypes.BOOL
user32.GetDC.argtypes = [wintypes.HWND]
user32.GetDC.restype = wintypes.HDC
user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
user32.ReleaseDC.restype = ctypes.c_int

gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT,
                            wintypes.UINT, ctypes.c_void_p,
                            ctypes.POINTER(BITMAPINFO), wintypes.UINT]
gdi32.GetDIBits.restype = ctypes.c_int
gdi32.DeleteObject.argtypes = [wintypes.HGDIOBJ]
gdi32.DeleteObject.restype = wintypes.BOOL

APPX_PREFIX = "appx:"
_APPX_KEY = (r"Local Settings\Software\Microsoft\Windows\CurrentVersion"
             r"\AppModel\Repository\Packages")


def _dib(hdc, hbitmap, size):
    """Read a GDI bitmap out as top-down BGRA, or None."""
    bmi = BITMAPINFO()
    bmi.bmiHeader.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.bmiHeader.biWidth = size
    bmi.bmiHeader.biHeight = -size   # negative height = top-down rows
    bmi.bmiHeader.biPlanes = 1
    bmi.bmiHeader.biBitCount = 32
    bmi.bmiHeader.biCompression = 0  # BI_RGB
    buf = (ctypes.c_char * (size * size * 4))()
    rows = gdi32.GetDIBits(hdc, hbitmap, 0, size, buf, ctypes.byref(bmi), 0)
    return bytes(buf) if rows else None


def icon_from_binary(path, size=64):
    """Icon 0 of an .exe/.dll/.ico as an RGBA image, or None.

    PrivateExtractIcons rather than ExtractIconEx: it takes the size we want,
    so Windows picks the closest resource in the file instead of always
    handing back the 32 px one.
    """
    from PIL import Image

    hicon = wintypes.HICON()
    got = user32.PrivateExtractIconsW(path, 0, size, size,
                                      ctypes.byref(hicon), None, 1, 0)
    if not got or not hicon.value:
        return None
    try:
        info = ICONINFO()
        if not user32.GetIconInfo(hicon, ctypes.byref(info)):
            return None
        hdc = user32.GetDC(None)
        try:
            raw = _dib(hdc, info.hbmColor, size)
            if raw is None:
                return None
            image = Image.frombuffer("RGBA", (size, size), raw, "raw", "BGRA", 0, 1)

            # Older icons carry no alpha in the colour bitmap; then the 1-bit
            # AND mask is the only transparency there is - and it is set where
            # the pixel should show through.
            if image.getchannel("A").getextrema() == (0, 0):
                mask_raw = _dib(hdc, info.hbmMask, size)
                if mask_raw:
                    mask = Image.frombuffer("RGBA", (size, size), mask_raw,
                                            "raw", "BGRA", 0, 1).convert("L")
                    image.putalpha(mask.point(lambda v: 0 if v > 127 else 255))
                else:
                    image.putalpha(255)
            return image
        finally:
            user32.ReleaseDC(None, hdc)
            if info.hbmColor:
                gdi32.DeleteObject(info.hbmColor)
            if info.hbmMask:
                gdi32.DeleteObject(info.hbmMask)
    finally:
        user32.DestroyIcon(hicon)


def appx_asset(spec):
    """'appx:<package prefix>\\<relative path>' -> a real path, or None.

    Store packages live in C:\\Program Files\\WindowsApps, whose root cannot be
    listed by a normal user - so a glob finds nothing even though the files
    inside are readable. The registry knows each installed package's folder,
    and a package can have several entries (architecture and resource splits),
    so take the first whose asset is actually there.
    """
    prefix, _, relative = spec[len(APPX_PREFIX):].partition("\\")
    if not prefix or not relative:
        return None
    try:
        with winreg.OpenKey(winreg.HKEY_CLASSES_ROOT, _APPX_KEY) as packages:
            index = 0
            while True:
                try:
                    name = winreg.EnumKey(packages, index)
                except OSError:
                    return None
                index += 1
                if not name.startswith(prefix):
                    continue
                try:
                    with winreg.OpenKey(packages, name) as entry:
                        root = winreg.QueryValueEx(entry, "PackageRootFolder")[0]
                except OSError:
                    continue
                candidate = os.path.join(root, relative)
                if os.path.exists(candidate):
                    return candidate
    except OSError:
        return None


def resolve(pattern):
    """One icon pattern -> a path on disk, or None."""
    if pattern.startswith(APPX_PREFIX):
        return appx_asset(pattern)
    hits = sorted(glob.glob(os.path.expandvars(pattern)))
    return hits[0] if hits else None


def _trim_padding(image, keep=0.85):
    """Crop a wide transparent margin so every tile is filled to the same degree.

    Some apps ship a logo that already sits in a lot of empty space; next to a
    full-bleed icon like WhatsApp's it looks half the size. Only outliers are
    touched: an icon that already uses `keep` of its canvas is left alone, and
    the crop is squared off centre so nothing gets stretched.
    """
    box = image.getchannel("A").getbbox()
    if box is None:
        return image
    left, top, right, bottom = box
    width, height = right - left, bottom - top
    if width >= image.width * keep and height >= image.height * keep:
        return image

    side = max(width, height)
    cx, cy = (left + right) // 2, (top + bottom) // 2
    half = side // 2
    return image.crop((cx - half, cy - half, cx - half + side, cy - half + side))


def load(patterns, fallback_binary=None, size=44):
    """The app's logo as an RGBA image of `size`, or None.

    Transparency is kept: the panel composites the logo straight onto its own
    tile, so the tile keeps the theme's colour and no plate is painted behind
    the artwork.
    """
    from PIL import Image

    image = None
    for pattern in patterns:
        path = resolve(pattern)
        if not path:
            continue
        try:
            image = Image.open(path).convert("RGBA")
            break
        except OSError:
            continue

    if image is None and fallback_binary and os.path.exists(fallback_binary):
        image = icon_from_binary(fallback_binary, 64)

    if image is None:
        return None

    # Logos are drawn with wildly different amounts of built-in margin; trim so
    # they all carry the same weight on screen.
    image = _trim_padding(image)
    return image.resize((size, size), Image.LANCZOS)
