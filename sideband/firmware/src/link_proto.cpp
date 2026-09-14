/*******************************************************************************
 * link_proto.cpp - the wire protocol, carrier-independent.
 *
 * Everything here works on lines of text and never touches a port: framing,
 * JSON, base64, artwork and icon reassembly, and the timeout that decides
 * whether the bridge is still there. A carrier (link_serial.cpp today, Wi-Fi
 * and BLE later) feeds bytes in through proto_feed() and hands over a writer
 * for the way out.
 *
 * This file used to be link_serial.cpp with Serial calls threaded through it.
 * They were only ever in three places - open, read, write - which is why the
 * split costs so little and why the protocol needs no second copy.
 ******************************************************************************/
#include "link_proto.h"
#include <ArduinoJson.h>
#include <stdarg.h>

// Big enough for one artwork chunk: 1024 base64 characters plus its JSON
// wrapper. Everything else on the wire is far shorter.
#define RX_LINE_MAX      1400
#define LINK_TIMEOUT_MS  4000   // no frame for this long => bridge considered gone
#define LOG_LINE_MAX     200    // longest debug line the protocol itself emits

static NowPlayingCb  s_cb = NULL;
static ArtworkCb     s_artCb = NULL;
static SysCb         s_sysCb = NULL;
static DeviceListCb  s_devCb = NULL;
static AppListCb     s_appCb = NULL;
static AppIconCb     s_iconCb = NULL;
static WifiCredsCb   s_credCb = NULL;
static char     s_line[RX_LINE_MAX];
static size_t   s_len = 0;
static uint32_t s_lastFrameMs = 0;
static bool     s_everConnected = false;

// Artwork reassembly. PSRAM: 18 KB of pixels has no business competing with
// LVGL's draw buffer for internal RAM, and the image is only read by the
// renderer, never written per frame.
static uint8_t *s_art = NULL;
static size_t   s_artLen = 0;
static int      s_artNext = -1;   // chunk index expected next, -1 = idle
static int      s_artTotal = 0;

// Menu icons, one slot per entry, reassembled the same way. 27 KB for six of
// them, so PSRAM again - and like the cover they are only ever read by the
// renderer, never written per frame.
static uint8_t *s_icons = NULL;
static size_t   s_iconLen = 0;
static int      s_iconApp = -1;    // entry being received, -1 = idle
static int      s_iconNext = -1;
static int      s_iconTotal = 0;
static uint8_t  s_iconHave = 0;    // bit per entry that holds a complete icon

static LinkWriter s_writer = NULL;
static LinkWriter s_mirror = NULL;

void proto_set_writer(LinkWriter writer)
{
  s_writer = writer;
}

void proto_set_debug_mirror(LinkWriter mirror)
{
  s_mirror = mirror;
}

// The single point where a line leaves the protocol. Both the command senders
// at the bottom of this file and link_log() go through it, which is why a
// carrier only has to supply one function to be fully wired up.
static void write_line(const char *line)
{
  if (s_writer) s_writer(line);
}

void link_log(const char *fmt, ...)
{
  char buf[LOG_LINE_MAX];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  write_line(buf);
  if (s_mirror) s_mirror(buf);
}

void proto_begin()
{
  s_len = 0;
  s_lastFrameMs = 0;

  s_art = (uint8_t *)heap_caps_malloc(ART_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!s_art)
  {
    s_art = (uint8_t *)malloc(ART_BYTES);
  }

  s_icons = (uint8_t *)heap_caps_malloc(APP_MAX * ICON_BYTES,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  // No fallback to internal RAM here: the menu can live without logos, and
  // taking 27 KB from LVGL's heap to draw them would be a bad trade.
  if (!s_icons) link_log("icon: PSRAM ayrilmadi, menu bas harf cizecek");
}

void link_on_now_playing(NowPlayingCb cb)
{
  s_cb = cb;
}

void link_on_artwork(ArtworkCb cb)
{
  s_artCb = cb;
}

void link_on_sys(SysCb cb)
{
  s_sysCb = cb;
}

void link_on_devices(DeviceListCb cb)
{
  s_devCb = cb;
}

void link_on_apps(AppListCb cb)
{
  s_appCb = cb;
}

void link_on_app_icon(AppIconCb cb)
{
  s_iconCb = cb;
}

void link_on_wifi_creds(WifiCredsCb cb)
{
  s_credCb = cb;
}

const uint8_t *link_app_icon(uint8_t index)
{
  if (!s_icons || index >= APP_MAX) return NULL;
  if (!(s_iconHave & (1u << index))) return NULL;
  return s_icons + (size_t)index * ICON_BYTES;
}

// Compact base64 decoder: writes into `out` and returns how many bytes landed.
// Characters outside the alphabet (including '=') simply end the run.
static size_t b64_decode(const char *in, uint8_t *out, size_t cap)
{
  static const int8_t rev[] = {
      62, -1, -1, -1, 63, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, -1, -1,
      -1, -1, -1, -1, -1,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11,
      12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, -1, -1, -1,
      -1, -1, -1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
      40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51};

  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;

  for (const char *p = in; *p; p++)
  {
    uint8_t c = (uint8_t)*p;
    if (c < 43 || c > 122) break;
    int8_t v = rev[c - 43];
    if (v < 0) break;

    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8)
    {
      bits -= 8;
      if (n >= cap) break;
      out[n++] = (uint8_t)((acc >> bits) & 0xFF);
    }
  }
  return n;
}

static void handle_artwork(JsonDocument &doc)
{
  int total = doc["n"] | 0;
  if (total <= 0)
  {
    s_artNext = -1;
    if (s_artCb) s_artCb(NULL, false);
    return;
  }
  if (!s_art) return;

  int idx = doc["i"] | 0;
  if (idx == 0)
  {
    s_artLen = 0;
    s_artNext = 0;
    s_artTotal = total;
  }
  // A chunk out of order means we missed one; wait for the next image rather
  // than committing a half-torn picture.
  if (idx != s_artNext || total != s_artTotal)
  {
    if (s_artNext >= 0) link_log("art: kayip parca (%d beklendi, %d geldi)", s_artNext, idx);
    s_artNext = -1;
    return;
  }

  const char *payload = doc["d"] | "";
  s_artLen += b64_decode(payload, s_art + s_artLen, ART_BYTES - s_artLen);
  s_artNext++;

  if (s_artNext >= s_artTotal)
  {
    if (s_artLen == ART_BYTES)
    {
      link_log("art: tamam");
      if (s_artCb) s_artCb(s_art, true);
    }
    else
    {
      link_log("art: eksik (%u/%u bayt)", (unsigned)s_artLen, (unsigned)ART_BYTES);
    }
    s_artNext = -1;
  }
}

bool link_connected()
{
  return s_everConnected && (millis() - s_lastFrameMs) < LINK_TIMEOUT_MS;
}

static void copy_field(char *dst, size_t cap, const char *src)
{
  if (!src) { dst[0] = '\0'; return; }
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = '\0';
}

static void handle_sys(JsonDocument &doc)
{
  SysInfo sys;
  copy_field(sys.clock,    SYS_CLOCK_LEN, doc["clk"]   | "");
  copy_field(sys.date,     SYS_DATE_LEN,  doc["date"]  | "");
  copy_field(sys.battName, SYS_BATT_LEN,  doc["bname"] | "");
  sys.cpu     = doc["cpu"]  | -1;
  sys.ram     = doc["ram"]  | -1;
  sys.netKBs  = doc["net"]  | 0;
  sys.battery = doc["batt"] | -1;
  if (s_sysCb) s_sysCb(sys);
}

static void handle_devices(JsonDocument &doc, bool isSource)
{
  DeviceList list;
  list.count  = 0;
  list.active = doc["a"]    | -1;
  list.lock   = doc["lock"] | -1;

  JsonArrayConst names = doc["d"].as<JsonArrayConst>();
  for (JsonVariantConst name : names)
  {
    if (list.count >= DEV_MAX) break;   // the panel only has room for DEV_MAX
    copy_field(list.names[list.count], DEV_NAME_LEN, name | "");
    list.count++;
  }
  // An index past the end would light a button that is not on screen.
  if (list.active >= (int8_t)list.count) list.active = -1;
  if (list.lock   >= (int8_t)list.count) list.lock   = -1;

  if (s_devCb) s_devCb(list, isSource);
}

static void handle_apps(JsonDocument &doc)
{
  AppList list;
  list.count = 0;

  JsonArrayConst names = doc["d"].as<JsonArrayConst>();
  for (JsonVariantConst name : names)
  {
    if (list.count >= APP_MAX) break;   // the menu only has room for APP_MAX
    copy_field(list.names[list.count], APP_NAME_LEN, name | "");
    list.count++;
  }

  if (s_appCb) s_appCb(list);
}

// Same shape as handle_artwork, with an entry index in front: chunks arrive in
// order for one app at a time, and anything out of order is dropped rather
// than committed half-torn.
static void handle_icon(JsonDocument &doc)
{
  int app = doc["a"] | -1;
  if (app < 0 || app >= APP_MAX || !s_icons) return;

  int total = doc["n"] | 0;
  if (total <= 0)
  {
    s_iconHave &= ~(1u << app);
    s_iconApp = -1;
    if (s_iconCb) s_iconCb((uint8_t)app);
    return;
  }

  int idx = doc["i"] | 0;
  if (idx == 0)
  {
    s_iconLen = 0;
    s_iconApp = app;
    s_iconNext = 0;
    s_iconTotal = total;
  }
  if (app != s_iconApp || idx != s_iconNext || total != s_iconTotal)
  {
    if (s_iconNext >= 0)
      link_log("icon: kayip parca (uygulama %d, %d beklendi, %d geldi)",
               app, s_iconNext, idx);
    s_iconNext = -1;
    return;
  }

  uint8_t *slot = s_icons + (size_t)app * ICON_BYTES;
  const char *payload = doc["d"] | "";
  s_iconLen += b64_decode(payload, slot + s_iconLen, ICON_BYTES - s_iconLen);
  s_iconNext++;

  if (s_iconNext >= s_iconTotal)
  {
    if (s_iconLen == ICON_BYTES)
    {
      s_iconHave |= (1u << app);
      link_log("icon: uygulama %d tamam", app);
      if (s_iconCb) s_iconCb((uint8_t)app);
    }
    else
    {
      link_log("icon: uygulama %d eksik (%u/%u bayt)", app,
               (unsigned)s_iconLen, (unsigned)ICON_BYTES);
    }
    s_iconNext = -1;
    s_iconApp = -1;
  }
}

// Credentials are read straight out of the parsed document: they live only for
// this call, and the store copies what it keeps. Nothing is logged about them
// beyond how many arrived - a password that reaches bridge.log is a password
// written to disk in the clear.
static void handle_wifi_creds(JsonDocument &doc)
{
  if (!s_credCb) return;

  WifiCred creds[CRED_MAX];
  uint8_t count = 0;

  JsonArrayConst list = doc["d"];
  for (JsonVariantConst entry : list)
  {
    if (count >= CRED_MAX) break;
    creds[count].ssid = entry[0] | "";
    creds[count].psk  = entry[1] | "";
    if (creds[count].ssid[0]) count++;
  }

  s_credCb(creds, count);
}

static void handle_line(const char *line)
{
  // Debug prints share this port; anything that isn't a JSON object is not
  // ours. Cheap guard before paying for a parse.
  if (line[0] != '{') return;

  JsonDocument doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok) return;

  const char *type = doc["t"] | "";

  if (strcmp(type, "art") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_artwork(doc);
    return;
  }
  if (strcmp(type, "sys") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_sys(doc);
    return;
  }
  if (strcmp(type, "outs") == 0 || strcmp(type, "srcs") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_devices(doc, type[0] == 's');
    return;
  }
  if (strcmp(type, "apps") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_apps(doc);
    return;
  }
  if (strcmp(type, "icon") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_icon(doc);
    return;
  }
  if (strcmp(type, "wifi") == 0)
  {
    s_lastFrameMs = millis();
    s_everConnected = true;
    handle_wifi_creds(doc);
    return;
  }
  if (strcmp(type, "np") != 0) return;

  NowPlaying np;
  copy_field(np.title,  NP_TITLE_LEN,  doc["title"]  | "");
  copy_field(np.artist, NP_ARTIST_LEN, doc["artist"] | "");
  copy_field(np.source, NP_SOURCE_LEN, doc["src"]    | "");
  np.playing    = doc["playing"] | false;
  np.posMs      = doc["pos"] | 0;
  np.durMs      = doc["dur"] | 0;
  np.hasSession = doc["has"] | true;
  np.volume     = doc["vol"] | 0;
  np.canSeek    = doc["seek"] | false;

  s_lastFrameMs = millis();
  s_everConnected = true;

  if (s_cb) s_cb(np);
}

void proto_feed(const uint8_t *data, size_t len)
{
  for (size_t i = 0; i < len; i++)
  {
    char c = (char)data[i];
    if (c == '\n' || c == '\r')
    {
      if (s_len)
      {
        s_line[s_len] = '\0';
        handle_line(s_line);
        s_len = 0;
      }
      continue;
    }
    if (s_len < RX_LINE_MAX - 1)
    {
      s_line[s_len++] = c;
    }
    else
    {
      s_len = 0; // overlong line - drop it and resync on the next newline
    }
  }
}

// Commands are short and their shape is fixed, so they are formatted straight
// into a small stack buffer rather than through ArduinoJson.
#define CMD_LINE_MAX 48

void link_send(LinkCmd cmd)
{
  const char *name = (cmd == CMD_NEXT) ? "next" : (cmd == CMD_PREV) ? "prev" : "toggle";
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"%s\"}", name);
  write_line(buf);
}

void link_send_seek(uint32_t posMs)
{
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"seek\",\"ms\":%u}", posMs);
  write_line(buf);
}

void link_send_volume(uint8_t volume)
{
  if (volume > 100) volume = 100;
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"vol\",\"v\":%u}", volume);
  write_line(buf);
}

void link_send_output(uint8_t index)
{
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"out\",\"i\":%u}", index);
  write_line(buf);
}

void link_send_source(int8_t index)
{
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"src\",\"i\":%d}", (int)index);
  write_line(buf);
}

void link_send_app(uint8_t index)
{
  char buf[CMD_LINE_MAX];
  snprintf(buf, sizeof(buf), "{\"c\":\"app\",\"i\":%u}", index);
  write_line(buf);
}
