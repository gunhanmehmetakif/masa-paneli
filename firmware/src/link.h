/*******************************************************************************
 * link.h - transport between the panel and the desktop bridge.
 *
 * The UI talks to the desktop only through this interface. Today it is carried
 * over the USB CDC serial port (link_serial.cpp); swapping in a Wi-Fi carrier
 * later means writing a second implementation of these functions, with no
 * change to main.cpp.
 *
 * Wire format is newline-delimited JSON, both directions. Any line that is not
 * JSON is debug text and is ignored by both ends, so Serial.println() stays
 * usable for logging.
 *
 *   bridge -> panel   {"t":"np","title":"...","artist":"...","src":"Spotify",
 *                      "playing":true,"pos":107000,"dur":293000,"has":true,
 *                      "vol":42,"seek":true}
 *   panel  -> bridge  {"c":"toggle"}  {"c":"next"}  {"c":"prev"}
 *                     {"c":"seek","ms":107000}     {"c":"vol","v":42}
 *
 * Cover art arrives as its own message, split across several lines because one
 * 96x96 RGB565 image is 18 KB and the receive buffer must stay small:
 *
 *   bridge -> panel   {"t":"art","i":0,"n":24,"d":"<base64 chunk>"}
 *                     {"t":"art","n":0}     -- no artwork for this track
 *
 * The system page is fed by three more messages. `sys` is a heartbeat, about
 * once a second; the two lists only move when the machine's devices or its
 * media sessions actually change, so they cost nothing while idle:
 *
 *   bridge -> panel   {"t":"sys","clk":"03:41","date":"5 Eylul Cuma",
 *                      "cpu":38,"ram":61,"net":1240,"batt":20,
 *                      "bname":"Redmi Buds 6 Lite"}
 *                     {"t":"outs","a":1,"d":["Hoparlor","Redmi Buds"]}
 *                     {"t":"srcs","a":0,"lock":-1,"d":["YouTube Music","Chrome"]}
 *                     {"t":"apps","d":["YouTube Music","KodBox Entegrasyon"]}
 *                     {"t":"icon","a":0,"i":0,"n":6,"d":"<base64>"}  menu logo
 *                     {"t":"icon","a":0,"n":0}   -- this app has no logo
 *                     {"t":"wifi","d":[["SSID","password"],...]}
 *
 * The Wi-Fi message is candidates, not an instruction: the panel's radio is
 * 2.4 GHz only and the desktop may well be on a band the panel cannot see, so
 * the list is offered and the panel joins whichever one its own scan finds.
 * Sent over whatever carrier is up, including the cable - which is how a panel
 * with no network yet gets its first password.
 *   panel  -> bridge  {"c":"out","i":1}    -- switch Windows' playback device
 *                     {"c":"src","i":-1}   -- pin a media session, -1 = follow
 *                     {"c":"app","i":0}    -- start an app from the menu
 ******************************************************************************/
#pragma once
#include <Arduino.h>

// Square edge of the cover on screen. RGB565, so 96*96*2 = 18432 bytes, in the
// byte order LVGL expects here (LV_COLOR_16_SWAP=1 -> big endian).
#define ART_SIZE  96
#define ART_BYTES (ART_SIZE * ART_SIZE * 2)

#define NP_TITLE_LEN  64
#define NP_ARTIST_LEN 64
#define NP_SOURCE_LEN 32

struct NowPlaying
{
  char title[NP_TITLE_LEN];
  char artist[NP_ARTIST_LEN];
  char source[NP_SOURCE_LEN];   // e.g. "Spotify"
  bool playing;
  uint32_t posMs;
  uint32_t durMs;
  bool hasSession;              // false = nothing is playing on the desktop
  uint8_t volume;               // desktop master volume, 0-100
  bool canSeek;                 // session accepts position changes
};

#define SYS_CLOCK_LEN 8
#define SYS_DATE_LEN  24
#define SYS_BATT_LEN  24

struct SysInfo
{
  char clock[SYS_CLOCK_LEN];    // "03:41"
  char date[SYS_DATE_LEN];      // "5 Eylul Cuma"
  int8_t   cpu;                 // percent, -1 when the bridge cannot tell
  int8_t   ram;                 // percent
  uint16_t netKBs;              // up + down, KB/s
  int8_t   battery;             // Bluetooth headset charge, -1 = none reported
  char     battName[SYS_BATT_LEN];
};

// Both the playback-device list and the media-session list use this shape.
// Names are pre-folded to ASCII by the bridge; the panel font has nothing else.
#define DEV_MAX       4
#define DEV_NAME_LEN 22

struct DeviceList
{
  uint8_t count;
  int8_t  active;   // what Windows is using right now, -1 if unknown
  int8_t  lock;     // sessions only: pinned entry, -1 = follow whatever plays
  char    names[DEV_MAX][DEV_NAME_LEN];
};

// Quick-launch entries the bridge offers. The panel only ever sends an index;
// what actually starts, and where it lives on the PC, is the bridge's business.
#define APP_MAX       6
#define APP_NAME_LEN 24

struct AppList
{
  uint8_t count;
  char    names[APP_MAX][APP_NAME_LEN];
};

// Menu icons. RGB565 like the cover, but with an alpha byte after each pixel
// (LV_IMG_CF_TRUE_COLOR_ALPHA): these are logos, and they are composited
// straight onto the tile so it keeps the theme's colour - a plate painted
// behind one would look pasted on.
#define ICON_SIZE  44
#define ICON_BYTES (ICON_SIZE * ICON_SIZE * 3)

enum LinkCmd
{
  CMD_TOGGLE,
  CMD_NEXT,
  CMD_PREV
};

typedef void (*NowPlayingCb)(const NowPlaying &np);

// `pixels` is ART_BYTES of RGB565 owned by the link and valid until the next
// artwork arrives; `valid` false means this track has no cover.
typedef void (*ArtworkCb)(const uint8_t *pixels, bool valid);

typedef void (*SysCb)(const SysInfo &sys);

typedef void (*AppListCb)(const AppList &list);

// Fired when entry `index` gains an icon, or loses the one it had.
typedef void (*AppIconCb)(uint8_t index);

// `isSource` false = playback devices, true = media sessions.
typedef void (*DeviceListCb)(const DeviceList &list, bool isSource);

// Wi-Fi networks the desktop knows the password to, offered as candidates.
// The panel decides which one it can actually reach - see wifi_store.h.
#define CRED_MAX 8

struct WifiCred
{
  const char *ssid;
  const char *psk;
};

typedef void (*WifiCredsCb)(const WifiCred *creds, uint8_t count);

// Debug text out, printf-style, with no trailing newline in the format. This
// is how the whole firmware logs - not Serial.println(), which only reaches
// anyone while the carrier happens to be a serial port.
//
// The line leaves through the live carrier. By the wire contract any line that
// is not a JSON object is log text, so the bridge records it verbatim and it
// lands in bridge.log whatever is carrying it. Carriers that are not the cable
// also mirror log lines to Serial, so the panel still talks when the network
// is the thing that is broken.
void link_log(const char *fmt, ...);

void link_begin();

// Pump the transport. Call from loop(); the callback fires on this thread, so
// it is safe to touch LVGL from inside it.
void link_poll();

void link_on_now_playing(NowPlayingCb cb);

void link_on_artwork(ArtworkCb cb);

void link_on_sys(SysCb cb);

void link_on_devices(DeviceListCb cb);

void link_on_apps(AppListCb cb);

void link_on_app_icon(AppIconCb cb);

// Fired when the desktop offers Wi-Fi candidates. The pointers are valid only
// for the duration of the call.
void link_on_wifi_creds(WifiCredsCb cb);

// ICON_BYTES of pixels for menu entry `index`, or NULL if none arrived.
const uint8_t *link_app_icon(uint8_t index);

// True while the bridge is alive - i.e. a frame arrived recently.
bool link_connected();

// True when the panel is not on a network and cannot get onto one by itself:
// nothing stored, or nothing reachable. The cable is the answer, so the UI
// says so rather than leaving a panel that is waiting to be told something
// looking like a panel that is broken.
bool link_needs_network();

void link_send(LinkCmd cmd);

// Jump playback to an absolute offset within the track.
void link_send_seek(uint32_t posMs);

// Set the desktop master volume, 0-100.
void link_send_volume(uint8_t volume);

// Make entry `index` of the last `outs` list Windows' default playback device.
void link_send_output(uint8_t index);

// Start entry `index` of the last `apps` list on the desktop.
void link_send_app(uint8_t index);

// Pin the panel to entry `index` of the last `srcs` list; -1 follows whatever
// the desktop is playing, which is the default.
void link_send_source(int8_t index);
