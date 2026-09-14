/*******************************************************************************
 * wifi_prov.cpp - see wifi_prov.h.
 ******************************************************************************/
#include "wifi_prov.h"
#include "wifi_store.h"
#include "link.h"

#include <WiFi.h>
#include <WiFiProv.h>

static bool s_active = false;
static char s_name[20] = {0};
static char s_pop[13] = {0};

// Name and proof-of-possession come from the MAC so they are fixed for this
// board and unguessable from across the street. Printing them is fine - they
// are what the phone has to be told - but they are the only thing standing
// between a stranger in BLE range and a provisioning session, which is why
// they are not a constant shared by every panel ever built.
static void derive_identity()
{
  if (s_name[0]) return;

  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(s_name, sizeof(s_name), "SIDEBAND-%02X%02X", mac[4], mac[5]);
  snprintf(s_pop, sizeof(s_pop), "%02x%02x%02x%02x", mac[2], mac[3], mac[4], mac[5]);
}

const char *wifi_prov_service_name()
{
  derive_identity();
  return s_name;
}

const char *wifi_prov_pop()
{
  derive_identity();
  return s_pop;
}

bool wifi_prov_active()
{
  return s_active;
}

static void on_event(arduino_event_t *event)
{
  switch (event->event_id)
  {
  case ARDUINO_EVENT_PROV_START:
    link_log("prov: BLE acik - cihaz \"%s\", pop %s", wifi_prov_service_name(),
             wifi_prov_pop());
    break;

  case ARDUINO_EVENT_PROV_CRED_RECV:
  {
    // Keep it ourselves as well as letting the manager try it: the store is a
    // list and survives a reflash, while the manager remembers one network in
    // its own NVS and WiFiMulti never looks there.
    const char *ssid = (const char *)event->event_info.prov_cred_recv.ssid;
    const char *psk  = (const char *)event->event_info.prov_cred_recv.password;
    if (wifi_store_add(ssid, psk))
    {
      link_log("prov: \"%s\" kaydedildi", ssid);   // name only, never the key
    }
    else
    {
      link_log("prov: \"%s\" kaydedilemedi (liste dolu olabilir)", ssid);
    }
    break;
  }

  case ARDUINO_EVENT_PROV_CRED_FAIL:
    // The phone shows its own error; this is for bridge.log, where someone
    // reading after the fact needs to know it was refused rather than absent.
    link_log("prov: reddedildi (parola yanlis ya da ag bulunamadi)");
    break;

  case ARDUINO_EVENT_PROV_CRED_SUCCESS:
    link_log("prov: kabul edildi");
    break;

  case ARDUINO_EVENT_PROV_END:
    s_active = false;
    link_log("prov: bitti, BLE kapandi");
    break;

  default:
    break;
  }
}

void wifi_prov_begin()
{
  if (s_active) return;

  derive_identity();
  WiFi.onEvent(on_event);

  // Take Wi-Fi all the way down before the Bluetooth controller comes up.
  //
  // Measured, not guessed: starting BLE while the Wi-Fi driver was still
  // retrying a failed join aborted inside the coexistence layer, with
  // esp_bt_controller_enable -> coex_enable -> coex_core_enable on the
  // backtrace. Software coexistence is compiled in and does work, but the
  // radio cannot be handed over while the other side is mid-scan. The
  // provisioning manager starts Wi-Fi again by itself, so nothing is lost.
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  delay(200);

  s_active = true;

  // FREE_BTDM hands the Bluetooth stack's memory back when provisioning ends,
  // which is what keeps this from costing anything in the steady state. It
  // also means BLE cannot be started again without a reboot.
  //
  // reset_provisioned is false: the manager's own record is not what we run
  // on - wifi_store is - so there is nothing to clear, and clearing it would
  // make the manager re-advertise on every boot.
  WiFiProv.beginProvision(WIFI_PROV_SCHEME_BLE,
                          WIFI_PROV_SCHEME_HANDLER_FREE_BTDM,
                          WIFI_PROV_SECURITY_1,
                          s_pop, s_name, NULL, NULL, false);
}
