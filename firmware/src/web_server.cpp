#include "web_server.h"
#include "actions.h"
#include "display.h"
#include "ha.h"
#include "settings.h"
#include "timekeeper.h"
#include "ui.h"
#include "weather.h"
#include "web_page.h"

#include <ArduinoOTA.h>
#include <Update.h>
#include <WebServer.h>

#include <WiFi.h>
#include <ArduinoJson.h>

namespace web {
namespace {

WebServer server(80);
uint32_t reboot_at = 0;

// The update form looks for this marker in the chosen file, to show its
// version and to warn about another project's firmware.bin. live.fw points
// into it, so the linker keeps the whole string in the image.
constexpr char FW_MARKER[] = "PET-PC-FW:" FW_VERSION;
const char* const FW_VERSION_STR = FW_MARKER + sizeof("PET-PC-FW:") - 1;

void send_state() {
    JsonDocument doc;
    JsonObject root = doc.to<JsonObject>();
    settings::to_json(root);

    JsonObject live = root["live"].to<JsonObject>();
    bool up = WiFi.status() == WL_CONNECTED;
    live["ip"]   = up ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
    live["rssi"] = up ? WiFi.RSSI() : 0;
    live["fw"]   = FW_VERSION_STR;
    live["chip"] = CONFIG_IDF_FIRMWARE_CHIP_ID;      // the page checks an update file against it
    live["heap"] = ESP.getFreeHeap();
    live["mode"] = (uint8_t)ui::mode();
    // The mirror below keeps updating while the glass is dark, so say so.
    live["screen_on"] = display::powered();
    live["time_ok"] = timekeeper::synced();
    live["uptime_s"] = millis() / 1000;
    live["ap"]       = (WiFi.getMode() & WIFI_AP) != 0;   // the hotspot is up (home WiFi failed at boot)

    JsonObject hl = live["ha"].to<JsonObject>();
    hl["status"] = ha::status_text();
    JsonArray vals = hl["values"].to<JsonArray>();
    for (uint8_t i = 0; i < settings::HA_SLOTS; i++) {
        const ha::Entity& e = ha::entity(i);
        vals.add(ha::kind(i) == ha::Kind::Unused ? "" : e.value);
    }

    weather::Current w = weather::get();
    JsonObject wx = root["wx"].to<JsonObject>();
    wx["valid"]  = w.valid;
    wx["temp"]   = w.temp_c;
    wx["desc"]   = w.desc;
    wx["age_s"]  = weather::data_age_s();

    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

void handle_settings() {
    String body = server.arg("plain");
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, body);
    if (err) {
        Serial.printf("[web] settings POST %u B — parse failed: %s\n",
                      (unsigned)body.length(), err.c_str());
        server.send(400, "application/json", "{\"error\":\"bad json\"}");
        return;
    }

    // New WiFi credentials only take effect on the next boot, so the client
    // needs to know whether to reboot us.
    char prev_ssid[sizeof(settings::state().wifi_ssid)];
    char prev_pass[sizeof(settings::state().wifi_pass)];
    strlcpy(prev_ssid, settings::state().wifi_ssid, sizeof(prev_ssid));
    strlcpy(prev_pass, settings::state().wifi_pass, sizeof(prev_pass));

    bool changed = settings::apply_json(doc.as<JsonVariantConst>());
    bool wifi_changed = strcmp(prev_ssid, settings::state().wifi_ssid) != 0
                     || strcmp(prev_pass, settings::state().wifi_pass) != 0;
    if (changed) {
        settings::save();
        // Re-apply the settings that other modules cache.
        timekeeper::begin();
        weather::refresh_now();
        ha::reconfigure();
        ArduinoOTA.setPassword(settings::access().ota_pass);
    }
    Serial.printf("[web] settings POST %u B -> %s%s (ssid='%s')\n",
                  (unsigned)body.length(), changed ? "saved" : "no change",
                  wifi_changed ? ", wifi changed" : "", settings::state().wifi_ssid);

    JsonDocument resp;
    resp["changed"]      = changed;
    resp["wifi_changed"] = wifi_changed;
    String out;
    serializeJson(resp, out);
    server.send(200, "application/json", out);
}

// The web page's virtual keys: the same actions as the real ones.
// ?key=left|center|right&hold=0|1
void handle_key() {
    String k = server.arg("key");
    bool hold = server.arg("hold") == "1";
    const char* result = "done";
    if (k == "left")        result = actions::run(actions::Side::Left, hold);
    else if (k == "right")  result = actions::run(actions::Side::Right, hold);
    else if (k == "center") hold ? ui::center_long() : ui::center_short();
    else { server.send(400, "application/json", "{\"error\":\"key must be left, center or right\"}"); return; }

    JsonDocument resp;
    resp["result"] = result;
    String out;
    serializeJson(resp, out);
    server.send(200, "application/json", out);
}

void handle_ha_test() {
    int code = ha::test();
    JsonDocument resp;
    resp["ok"]   = code == 200;
    resp["http"] = code;
    String out;
    serializeJson(resp, out);
    server.send(200, "application/json", out);
}

void handle_shot() {
    size_t n = display::bmp_size();
    uint8_t* bmp = (uint8_t*)malloc(n);
    if (!bmp) { server.send(503, "text/plain", "out of memory"); return; }
    display::to_bmp(bmp);
    server.setContentLength(n);
    server.send(200, "image/bmp", "");
    server.client().write(bmp, n);
    free(bmp);
}

}  // namespace

// Every route requires HTTP Basic auth (settings::access()). The browser
// asks once, then re-sends them on the page's own fetch() calls.
// Answer only requests addressed to this device (DNS-rebinding guard) and
// refuse state changes started by another site (CSRF): a cached Basic-auth
// login would otherwise be replayed by the browser.
bool host_allowed(String h) {
    int colon = h.indexOf(':');
    if (colon >= 0) h = h.substring(0, colon);
    h.toLowerCase();
    String name = settings::state().hostname;
    name.toLowerCase();
    return h.isEmpty() || h == WiFi.localIP().toString() || h == WiFi.softAPIP().toString()
        || h == name || h == name + ".local";
}

bool request_allowed() {
    if (!host_allowed(server.hostHeader())) return false;
    if (server.method() != HTTP_GET && server.hasHeader("Origin")) {
        String o = server.header("Origin");
        int s = o.indexOf("://");
        if (s < 0 || !host_allowed(o.substring(s + 3))) return false;
    }
    return true;
}

bool logged_in() {
    return server.authenticate(settings::access().user, settings::access().web_pass);
}

template <typename F>
std::function<void()> authed(F fn) {
    return [fn]() {
        if (!request_allowed()) {
            server.send(403, "text/plain", "Forbidden");
            return;
        }
        if (!logged_in()) {
            server.requestAuthentication(BASIC_AUTH, "PET-PC");
            return;
        }
        fn();
    };
}

// ── Firmware upload ─────────────────────────────────────────────────────────
// POST /api/update, the body being firmware.bin itself (not a multipart form),
// so Content-Length is the image size. WebServer hands the body over in chunks
// while it is still parsing the request, BEFORE the route's own handler: the
// access checks therefore have to be repeated here, ahead of any flash write.
enum class Upload : uint8_t { None, Writing, Done, Failed };
Upload upload_state = Upload::None;
String upload_error;

void upload_fail(const String& why) {
    if (Update.isRunning()) Update.abort();
    upload_state = Upload::Failed;
    upload_error = why;
    Serial.printf("[update] %s\n", why.c_str());
    ui::toast("UPDATE", "failed", 3000);
}

// An app image for this chip? Update itself only checks the first byte, which
// firmware.factory.bin (it starts with the bootloader) has as well. Only an
// app has the descriptor magic after the 24-byte image and 8-byte segment headers.
bool is_app_image(const uint8_t* b, size_t n) {
    static const uint8_t kAppDesc[] = {0x32, 0x54, 0xCD, 0xAB};
    uint16_t chip = n >= 36 ? b[12] | (b[13] << 8) : 0xFFFF;
    return n >= 36 && b[0] == 0xE9 && chip == CONFIG_IDF_FIRMWARE_CHIP_ID
        && memcmp(b + 32, kAppDesc, sizeof(kAppDesc)) == 0;
}

void upload_chunk() {
    if (!server.hasRaw()) return;        // a multipart form: handle_update() refuses it
    HTTPRaw& raw = server.raw();
    static uint8_t last_pct;

    switch (raw.status) {
        case RAW_START:
            upload_state = Upload::None;
            upload_error = "";
            if (!request_allowed() || !logged_in()) {
                server.client().stop();  // do not sit through the body
                return;
            }
            // Same reason as ArduinoOTA.setTimeout() in main.cpp: a weak link
            // has multi-second gaps.
            server.client().setTimeout(15000);
            last_pct = 255;
            if (Update.isRunning()) Update.abort();
            if (server.clientContentLength() <= 0) { upload_fail("the request has no file in it"); return; }
            if (!Update.begin(server.clientContentLength())) { upload_fail(Update.errorString()); return; }
            upload_state = Upload::Writing;
            Serial.printf("[update] receiving %d B\n", server.clientContentLength());
            ui::toast("UPDATE", "starting", 0);
            break;

        case RAW_WRITE: {
            if (upload_state != Upload::Writing) return;   // refused: just drain the rest
            if (raw.totalSize == raw.currentSize && !is_app_image(raw.buf, raw.currentSize)) {
                upload_fail("not an app image for this board - use firmware.bin, not firmware.factory.bin");
                return;
            }
            if (Update.write(raw.buf, raw.currentSize) != raw.currentSize) {
                upload_fail(Update.errorString());
                return;
            }
            uint8_t pct = (uint64_t)raw.totalSize * 100 / server.clientContentLength();
            if (pct == last_pct) return;
            last_pct = pct;
            char sub[8];
            snprintf(sub, sizeof(sub), "%u%%", pct);
            ui::toast("UPDATE", sub, 0);
            break;
        }

        case RAW_END:
            if (upload_state != Upload::Writing) return;
            // end() verifies the image's checksum and only then makes it the boot slot.
            if (!Update.end()) { upload_fail(Update.errorString()); return; }
            upload_state = Upload::Done;
            break;

        case RAW_ABORTED:
            if (upload_state == Upload::Writing) upload_fail("the connection dropped");
            break;
    }
}

void handle_update() {
    bool ok = upload_state == Upload::Done;
    JsonDocument resp;
    resp["ok"] = ok;
    if (!ok) resp["error"] = upload_error.length() ? upload_error : String("send firmware.bin as the raw request body");
    upload_state = Upload::None;
    String out;
    serializeJson(resp, out);
    server.send(ok ? 200 : 400, "application/json", out);
    if (!ok) return;
    Serial.println(F("[update] done, restarting"));
    ui::toast("UPDATE", "rebooting", 0);
    reboot_at = millis() + 500;          // let the response flush first
}

void begin() {
    static const char* kCollect[] = {"Origin"};
    server.collectHeaders(kCollect, 1);
    // send_P streams the page straight from flash instead of copying ~30 KB into a String.
    server.on("/", HTTP_GET, authed([]() { server.send_P(200, "text/html", INDEX_HTML); }));
    server.on("/api/state",    HTTP_GET,  authed(send_state));
    server.on("/api/settings", HTTP_POST, authed(handle_settings));
    server.on("/api/key",      HTTP_POST, authed(handle_key));
    server.on("/api/mode",     HTTP_POST, authed([]() {
        ui::next_mode();
        server.send(200, "application/json", "{\"ok\":true}");
    }));
    server.on("/api/reboot",   HTTP_POST, authed([]() {
        server.send(200, "application/json", "{\"ok\":true}");
        reboot_at = millis() + 500;      // let the response flush first
    }));
    server.on("/api/update",   HTTP_POST, authed(handle_update), upload_chunk);
    server.on("/api/ha/test",  HTTP_POST, authed(handle_ha_test));
    server.on("/shot.bmp",     HTTP_GET,  authed(handle_shot));
    server.onNotFound([]() { server.send(404, "text/plain", "not found"); });
    server.begin();
    Serial.println(F("[web] listening on :80"));
}

void tick() {
    server.handleClient();
    if (reboot_at && (int32_t)(millis() - reboot_at) >= 0) ESP.restart();
}

}  // namespace web
