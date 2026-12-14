/*******************************************************************************
 * link_wifi.cpp - Wi-Fi carrier.
 *
 * The panel is the TCP *server* and the bridge connects to it. That is the
 * opposite of what you would expect from a panel, and it is deliberate:
 *
 *   - Windows rates this machine's network Public, so its firewall is in the
 *     restrictive profile. A process making outbound connections is never
 *     prompted; a process listening is. Putting the socket on the panel keeps
 *     the bridge silent on that front.
 *   - The bridge restarts far more often than the panel does (it is what gets
 *     stopped before every upload). A client that reconnects on its own is
 *     less machinery than a panel that has to be told where to dial.
 *
 * Finding each other without a fixed address is two mechanisms on purpose.
 * mDNS is the tidy one; the UDP beacon is there because multicast quietly
 * disappears on guest networks, phone hotspots and some mesh routers, and a
 * panel that cannot be found looks exactly like a panel that is broken.
 *
 * When there is no network to join this carrier simply stays down and says so
 * through wifi_carrier_needs_network(). The cable is the answer to that, and
 * the cable is already there - it is what powers the board.
 ******************************************************************************/
#include "link_carrier.h"
#include "link.h"
#include "wifi_store.h"

#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>

#define LINK_TCP_PORT     3141
#define BEACON_PORT       3142
#define BEACON_EVERY_MS   2000
#define MDNS_HOSTNAME     "sideband"
#define MDNS_SERVICE      "sideband"

// A blocking scan-and-join takes seconds. At boot that is free - main.cpp
// calls link_begin() before the screen exists - but once the UI is running it
// would freeze LVGL, so afterwards we lean on the Wi-Fi driver's own
// reconnect and only pay for a fresh scan if that has been failing for a long
// time.
#define JOIN_TIMEOUT_MS   12000
#define RESCAN_AFTER_MS   60000

static WiFiMulti  s_multi;
static WiFiServer s_server(LINK_TCP_PORT);
static WiFiClient s_client;
static WiFiUDP    s_udp;

static uint32_t s_lastBeacon = 0;
static uint32_t s_downSince = 0;
static bool     s_wasUp = false;
static bool     s_hadClient = false;
static bool     s_started = false;   // any network stored at all

static void announce()
{
  IPAddress ip = WiFi.localIP();

  if (!MDNS.begin(MDNS_HOSTNAME))
  {
    link_log("wifi: mDNS baslamadi");
  }
  else
  {
    // Advertised as its own service type rather than _tcp generic, so the
    // bridge can find the panel without knowing its hostname or address.
    MDNS.addService(MDNS_SERVICE, "tcp", LINK_TCP_PORT);
    link_log("wifi: mDNS %s.local, _%s._tcp:%d",
             MDNS_HOSTNAME, MDNS_SERVICE, LINK_TCP_PORT);
  }

  s_udp.begin(BEACON_PORT);
  link_log("wifi: %s, IP %s, dinleniyor :%d",
           WiFi.SSID().c_str(), ip.toString().c_str(), LINK_TCP_PORT);
}

// One UDP datagram saying where the panel is. Small enough that sending it
// every couple of seconds costs nothing, and it is the only thing that works
// when the network swallows multicast.
static void beacon()
{
  if (millis() - s_lastBeacon < BEACON_EVERY_MS) return;
  s_lastBeacon = millis();

  char msg[96];
  snprintf(msg, sizeof(msg), "{\"sideband\":1,\"ip\":\"%s\",\"port\":%d}",
           WiFi.localIP().toString().c_str(), LINK_TCP_PORT);

  s_udp.beginPacket(IPAddress(255, 255, 255, 255), BEACON_PORT);
  s_udp.write((const uint8_t *)msg, strlen(msg));
  s_udp.endPacket();
}

static bool join(uint32_t timeoutMs)
{
  return s_multi.run(timeoutMs) == WL_CONNECTED;
}

// Hand the stored list to WiFiMulti. Returns how many it took.
static uint8_t load_candidates()
{
  const uint8_t count = wifi_store_count();
  for (uint8_t i = 0; i < count; i++)
  {
    WifiNet net;
    if (wifi_store_get(i, net)) s_multi.addAP(net.ssid, net.psk);
  }
  return count;
}

// Credentials arriving over the cable are the whole point of the cable. Take
// them without a reboot.
//
// Joining here would be wrong even though it is tempting: this runs from a
// protocol callback, which runs from loop(), and a scan-and-join blocks for
// seconds. Instead the new list goes in and the rescan the poll already knows
// how to do is made due immediately, so the hitch happens where it is already
// accounted for.
static void creds_changed()
{
  if (!load_candidates()) return;

  if (!s_started)
  {
    // First network this panel has ever been given: the radio was never
    // started, so start it now.
    s_started = true;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
  }
  if (WiFi.status() == WL_CONNECTED) return;
  s_downSince = millis() - RESCAN_AFTER_MS - 1;
}

bool wifi_carrier_begin()
{
  wifi_store_on_change(creds_changed);

  const uint8_t count = load_candidates();
  if (!count)
  {
    // Nothing stored. Leave the radio alone entirely and wait for the cable.
    link_log("wifi: kayitli ag yok - USB'den ag bilgisi bekleniyor");
    return false;
  }

  s_started = true;
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);        // latency over the milliamps; the panel is mains-fed
  WiFi.setAutoReconnect(true);

  link_log("wifi: %u aday, baglaniliyor", (unsigned)count);

  // Safe to block: the screen does not exist yet.
  if (join(JOIN_TIMEOUT_MS))
  {
    s_wasUp = true;
    s_server.begin();
    s_server.setNoDelay(true);  // commands are tiny; Nagle would sit on them
    announce();
    return true;
  }

  s_downSince = millis();
  link_log("wifi: baglanamadi, arka planda denemeye devam");
  return false;
}

void wifi_carrier_poll()
{
  if (!s_started) return;

  const bool up = (WiFi.status() == WL_CONNECTED);

  if (up != s_wasUp)
  {
    s_wasUp = up;
    if (up)
    {
      s_downSince = 0;
      s_server.begin();
      s_server.setNoDelay(true);
      announce();
    }
    else
    {
      link_log("wifi: baglanti dustu");
      s_downSince = millis();
      s_client.stop();
      s_hadClient = false;
    }
  }

  if (!up)
  {
    // The driver retries on its own. Only when that has got nowhere for a
    // while do we pay for a scan, which costs a visible hitch in the UI.
    if (s_downSince && millis() - s_downSince > RESCAN_AFTER_MS)
    {
      s_downSince = millis();
      link_log("wifi: yeniden taraniyor (kisa donma olabilir)");
      join(JOIN_TIMEOUT_MS);
    }
    return;
  }

  if (!s_client || !s_client.connected())
  {
    if (s_hadClient)
    {
      link_log("wifi: kopru ayrildi");
      s_hadClient = false;
    }
    WiFiClient incoming = s_server.available();
    if (incoming)
    {
      s_client = incoming;
      s_client.setNoDelay(true);
      s_hadClient = true;
      link_log("wifi: kopru baglandi (%s)",
               s_client.remoteIP().toString().c_str());
    }
  }

  beacon();
}

bool wifi_carrier_has_peer()
{
  return s_started && s_client && s_client.connected();
}

bool wifi_carrier_needs_network()
{
  return !s_started || WiFi.status() != WL_CONNECTED;
}

size_t wifi_carrier_read(uint8_t *buf, size_t cap)
{
  if (!wifi_carrier_has_peer()) return 0;
  int avail = s_client.available();
  if (avail <= 0) return 0;
  if ((size_t)avail > cap) avail = (int)cap;
  int n = s_client.read(buf, (size_t)avail);
  return n > 0 ? (size_t)n : 0;
}

void wifi_carrier_write(const char *line)
{
  if (!wifi_carrier_has_peer()) return;
  s_client.print(line);
  s_client.print('\n');
}
