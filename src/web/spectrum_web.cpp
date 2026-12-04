#include "spectrum_web.h"
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <ArduinoJson.h>
#include "hardware/as7341.h"
#include "services/optical_color.h"
#include "web/web_access.h"
#include "web/web_server.h"

void spectrumRoutes(WebServer& server) {
  server.on("/api/as7341", HTTP_GET, [&server]() {
    if (!webRequire(server, GATE_CONFIG, "AS7341")) return;
    const auto& r = Spectrum::reading();
    JsonDocument doc;
    doc["status"] = r.status;
    doc["present"] = r.present;
    doc["busy"] = r.busy;
    doc["elapsed"] = r.elapsed;
    doc["saturated"] = r.saturated;
    doc["ceiling"] = r.ceiling;
    doc["valid"] = r.valid;
    if (r.valid) {
      auto values = doc["channels"].to<JsonArray>();
      for (auto value : r.channels) values.add(value);
    }
    String body;
    serializeJson(doc, body);
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", body);
  });
  server.on("/api/as7341", HTTP_POST, [&server]() {
    if (!webRequire(server, GATE_CONFIG, "AS7341")) return;
    const auto number = [&server](const char* key) {
      const String value = server.arg(key);
      if (!value.length() || value.length() > 3) return -1;
      for (char c : value) if (c < '0' || c > '9') return -1;
      return int(value.toInt());
    };
    if (otaWebUploadActive() || Color::busy() ||
        !Spectrum::start(number("gain"), number("ms"), number("current"), server.arg("light") == "on")) {
      server.send(409);
      return;
    }
    server.send(202);
  });
}
#endif
