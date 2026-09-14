/*******************************************************************************
 * wifi_store.cpp - see wifi_store.h.
 *
 * Kept in one NVS blob rather than a key per network: the list is small, it is
 * always read whole, and one blob means one write when it changes. Preferences
 * handles the wear levelling underneath.
 ******************************************************************************/
#include "wifi_store.h"
#include "link.h"

#include <Preferences.h>

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#define HAVE_SEED 1
#endif

#define NVS_NAMESPACE  "sideband-wifi"
#define NVS_KEY        "nets"

static WifiNet s_nets[WIFI_MAX_NETS];
static uint8_t s_count = 0;
static void (*s_changed)() = NULL;
// Set while a batch is being applied, so a list of eight networks notifies
// once at the end rather than eight times on the way through.
static bool s_batching = false;

static void notify()
{
  if (s_batching) return;
  if (s_changed) s_changed();
}

void wifi_store_on_change(void (*cb)())
{
  s_changed = cb;
}

static void load()
{
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true))   // read-only
  {
    s_count = 0;
    return;
  }

  size_t bytes = prefs.getBytesLength(NVS_KEY);
  size_t usable = bytes - (bytes % sizeof(WifiNet));
  if (usable > sizeof(s_nets)) usable = sizeof(s_nets);

  if (usable)
  {
    prefs.getBytes(NVS_KEY, s_nets, usable);
    s_count = (uint8_t)(usable / sizeof(WifiNet));
  }
  else
  {
    s_count = 0;
  }
  prefs.end();
}

static void save()
{
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false))
  {
    link_log("wifi: NVS yazilamadi");
    return;
  }
  prefs.putBytes(NVS_KEY, s_nets, (size_t)s_count * sizeof(WifiNet));
  prefs.end();
}

uint8_t wifi_store_count()
{
  return s_count;
}

bool wifi_store_get(uint8_t index, WifiNet &out)
{
  if (index >= s_count) return false;
  out = s_nets[index];
  return true;
}

bool wifi_store_add(const char *ssid, const char *psk)
{
  if (!ssid || !ssid[0]) return false;
  if (strlen(ssid) >= WIFI_SSID_LEN) return false;
  if (psk && strlen(psk) >= WIFI_PSK_LEN) return false;

  // Same SSID twice is a password change, not a second entry.
  for (uint8_t i = 0; i < s_count; i++)
  {
    if (strcmp(s_nets[i].ssid, ssid) == 0)
    {
      strncpy(s_nets[i].psk, psk ? psk : "", WIFI_PSK_LEN - 1);
      s_nets[i].psk[WIFI_PSK_LEN - 1] = '\0';
      save();
      notify();
      return true;
    }
  }

  if (s_count >= WIFI_MAX_NETS) return false;

  strncpy(s_nets[s_count].ssid, ssid, WIFI_SSID_LEN - 1);
  s_nets[s_count].ssid[WIFI_SSID_LEN - 1] = '\0';
  strncpy(s_nets[s_count].psk, psk ? psk : "", WIFI_PSK_LEN - 1);
  s_nets[s_count].psk[WIFI_PSK_LEN - 1] = '\0';
  s_count++;
  save();
  notify();
  return true;
}

void wifi_store_clear()
{
  s_count = 0;
  save();
}

// The bridge sends the whole list it knows about, so a message replaces what
// is here rather than adding to it - otherwise a network removed on the PC
// would live on in the panel forever.
static void on_creds(const WifiCred *creds, uint8_t count)
{
  s_count = 0;
  uint8_t taken = 0;
  s_batching = true;
  for (uint8_t i = 0; i < count; i++)
  {
    if (wifi_store_add(creds[i].ssid, creds[i].psk)) taken++;
  }
  s_batching = false;
  link_log("wifi: %u ag kaydedildi", taken);
  notify();
}

void wifi_store_begin()
{
  load();

#ifdef HAVE_SEED
  // Bring-up convenience: if nothing has ever been provisioned, fall back to
  // whatever was compiled in. Once the bridge has sent a list this never runs
  // again, and a clone without the header builds fine.
  if (s_count == 0)
  {
    const size_t seeds = sizeof(WIFI_CANDIDATES) / sizeof(WIFI_CANDIDATES[0]);
    for (size_t i = 0; i < seeds; i++)
    {
      wifi_store_add(WIFI_CANDIDATES[i].ssid, WIFI_CANDIDATES[i].psk);
    }
    if (s_count) link_log("wifi: %u ag derlemeden alindi", s_count);
  }
#endif

  link_on_wifi_creds(on_creds);
}
