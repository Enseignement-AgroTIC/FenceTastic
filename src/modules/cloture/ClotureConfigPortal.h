#pragma once

#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE && defined(ARCH_ESP32) && HAS_WIFI

class ClotureModule;
class WebServer;
class DNSServer;
class String;

namespace cloture
{

// Wi-Fi access point + captive portal serving the configuration page. Runs on the module thread only.
class ConfigPortal
{
  public:
    explicit ConfigPortal(ClotureModule &module) : mod(module) {}
    bool begin();
    void loop();
    const char *ssid() const { return ssidBuf; }

  private:
    void handleRoot();
    void handleState();
    void handleFence();
    void handleSend();
    void handleDiscover();
    void handleCaptive();
    void flush(String &buf, bool force);

    ClotureModule &mod;
    WebServer *server = nullptr;
    DNSServer *dns = nullptr;
    char ssidBuf[20] = {0};
};

} // namespace cloture

#endif
