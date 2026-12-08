#pragma once

#include "water_history.h"
#include "water_config.h"
#include "water_network.h"
#include "water_setup.h"
#include "water_backup.h"
#include "esphome/components/web_server_base/web_server_base.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/helpers.h"

namespace water {

// The HTTP task reads a cached JSON snapshot, never the live/persisted state.
// Generate the snapshot in the main loop, and only hold the mutex while copying.
class HistoryWebHandler : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest *request) const override {
    std::array<char, AsyncWebServerRequest::URL_BUF_SIZE> buffer{};
    const auto url = request->url_to(buffer);
    if (request->method() == HTTP_GET && url == "/") {
      esphome::LockGuard guard(mutex_);
      return setup_active_;
    }
    return (request->method() == HTTP_GET &&
        (url == "/water/history" || url == "/water/graphs" || url == "/water/config" || url == "/water/configuration" ||
         url == "/water/network" || url == "/water/network-settings" || url == "/water/export" ||
         url == "/water/backup-status" || url == "/water/export-consumption" || url == "/water/export-configuration")) ||
        (request->method() == HTTP_POST && (url == "/water/configuration" || url == "/water/network-settings" || url == "/water/restore-consumption"));
  }

  void handleRequest(AsyncWebServerRequest *request) override {
    std::array<char, AsyncWebServerRequest::URL_BUF_SIZE> buffer{};
    const auto url = request->url_to(buffer);
    if (request->method() == HTTP_GET && url == "/") {
      request->redirect("/water/network");
      return;
    }
    if (request->method() == HTTP_POST) {
      if (url == "/water/restore-consumption") handle_restore_(request);
      else if (url == "/water/network-settings") handle_network_command_(request);
      else handle_config_command_(request);
      return;
    }
    if (url == "/water/graphs" || url == "/water/config" || url == "/water/network" || url == "/water/export") {
      // Match the root page's shared, firmware-hosted CSS and JavaScript.
      request->send(200, "text/html",
          "<!doctype html><html lang=en><head><meta charset=utf-8>"
          "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
          "<link rel=stylesheet href=\"/0.css\">"
          "<title>Water monitor</title></head><body>"
          "<noscript>Enable JavaScript to use the water monitor. "
          "<a href=\"/\">Device dashboard</a></noscript>"
          "<script type=module src=\"/0.js\"></script></body></html>");
      return;
    }
    std::string snapshot;
    {
      esphome::LockGuard guard(mutex_);
      if ((url == "/water/export-consumption" || url == "/water/export-configuration") &&
          (!backups_ready_ || (url == "/water/export-consumption" && !backup_has_meter_))) {
        request->send(409, "application/json", "{\"error\":\"Wait for receiver setup and select a meter before exporting consumption\"}");
        return;
      }
      snapshot = url == "/water/configuration" ? config_snapshot_ :
          url == "/water/network-settings" ? network_snapshot_ :
          url == "/water/export-consumption" ? consumption_backup_ :
          url == "/water/export-configuration" ? configuration_backup_ :
          url == "/water/backup-status" ? backup_status_ : snapshot_;
      if (url == "/water/backup-status") {
        JsonDocument status;
        deserializeJson(status, snapshot);
        status["request_id"] = restore_request_id_;
        status["result"] = restore_result_;
        status["message"] = restore_message_;
        snapshot.clear(); serializeJson(status, snapshot);
      }
    }
    auto *response = request->beginResponse(200, "application/json", snapshot);
    response->addHeader("Cache-Control", "no-store");
    if (url == "/water/export-consumption") response->addHeader("Content-Disposition", "attachment; filename=water-consumption.json");
    if (url == "/water/export-configuration") response->addHeader("Content-Disposition", "attachment; filename=water-configuration.json");
    request->send(response);
  }

  // ESP-IDF delivers JSON bodies in chunks. Bound memory and reject incomplete
  // uploads; the HTTP task alone owns this temporary buffer.
  void handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) override {
    std::array<char, AsyncWebServerRequest::URL_BUF_SIZE> buffer{};
    if (request->url_to(buffer) != "/water/restore-consumption") return;
    if (index == 0) { restore_body_.clear(); restore_body_request_ = request; }
    if (total > BACKUP_MAX_BYTES || restore_body_request_ != request || index != restore_body_.size()) return;
    if (len <= BACKUP_MAX_BYTES - restore_body_.size()) restore_body_.append(reinterpret_cast<char *>(data), len);
  }

  bool take_restore(std::string &json, uint32_t &request_id) {
    esphome::LockGuard guard(mutex_);
    if (!restore_pending_) return false;
    json = std::move(restore_json_); request_id = restore_request_id_;
    restore_pending_ = false;
    return true;
  }
  void finish_restore(uint32_t request_id, bool success, const char *message) {
    esphome::LockGuard guard(mutex_);
    if (request_id != restore_request_id_) return;
    restore_in_flight_ = false;
    restore_result_ = success ? "applied" : "error";
    restore_message_ = message;
  }
  void update_backups(const MeterProfile &profile, const NetworkValues &network, const char *timezone) {
    JsonDocument consumption, config, status;
    export_consumption(consumption, profile, timezone);
    config["format"] = "water-configuration"; config["version"] = 1;
    config["passwords_included"] = false;
    config["meter"] = profile.selected.valid() ? profile.selected.key() : "";
    config["timezone"] = timezone; config["radio_mode"] = "T1";
    auto settings = config["network"].to<JsonObject>();
    settings["ssid"] = network.ssid; settings["hostname"] = network.hostname;
    settings["mqtt_enabled"] = network.mqtt_enabled;
    settings["mqtt_host"] = network.mqtt_host; settings["mqtt_port"] = network.mqtt_port;
    settings["mqtt_client_id"] = network.mqtt_client_id; settings["mqtt_username"] = network.mqtt_username;
    settings["wifi_password_set"] = network.wifi_password[0] != 0;
    settings["mqtt_password_set"] = network.mqtt_password[0] != 0;
    status["schema"] = 1; status["ready"] = true;
    status["meter"] = config["meter"]; status["last_reading_at"] = profile.history.last_epoch();
    unsigned hours = 0, days = 0, months = 0;
    for (const auto &bucket : profile.history.hours()) if (bucket.key) ++hours;
    for (const auto &bucket : profile.history.days()) if (bucket.key) ++days;
    for (const auto &bucket : profile.monthly.months()) if (bucket.key) ++months;
    status["hours"] = hours; status["days"] = days; status["months"] = months;
    std::string c, n, b;
    serializeJson(consumption, c); serializeJson(config, n); serializeJson(status, b);
    esphome::LockGuard guard(mutex_);
    backups_ready_ = true; backup_has_meter_ = profile.selected.valid();
    consumption_backup_.swap(c); configuration_backup_.swap(n); backup_status_.swap(b);
  }

  bool take_network_command(NetworkEdit &edit, uint32_t &request_id) {
    esphome::LockGuard guard(mutex_);
    if (!network_command_pending_) return false;
    edit = network_edit_;
    // Remove submitted passwords from the HTTP task's pending command copy.
    network_edit_ = NetworkEdit();
    request_id = network_request_id_;
    network_command_pending_ = false;
    return true;
  }

  void finish_network_command(uint32_t request_id, bool success, const char *message) {
    esphome::LockGuard guard(mutex_);
    if (request_id != network_request_id_) return;
    network_in_flight_ = false;
    network_result_ = success ? "applied" : "error";
    network_message_ = message;
  }

  void update_network(const NetworkState &state, const NetworkRuntime &runtime,
                      bool wifi_connected, bool mqtt_connected, const std::string &ip_address) {
    JsonDocument doc;
    doc["schema"] = 1;
    doc["revision"] = state.revision;
    doc["ready"] = runtime.ready;
    doc["phase"] = runtime.reboot_at_ms ? "restarting" :
        runtime.connection_test.running() ? "testing" : runtime.storage_error ? "storage_error" : "ready";
    doc["message"] = runtime.message;
    doc["wifi_connected"] = wifi_connected;
    doc["mqtt_connected"] = mqtt_connected;
    doc["ip_address"] = ip_address;
    doc["effective_client_id"] = runtime.effective_client_id;
    auto setup = doc["setup_ap"].to<JsonObject>();
    setup["active"] = runtime.setup_active;
    setup["ssid"] = runtime.setup_ssid;
    setup["url"] = SETUP_URL;
    // The hotspot password is displayed on the OLED, never returned over HTTP.
    setup["password_on_oled"] = true;
    auto settings = doc["settings"].to<JsonObject>();
    // Whitelist the public fields: no password values enter a JSON response.
    settings["ssid"] = runtime.values.ssid;
    settings["hostname"] = runtime.values.hostname;
    settings["mqtt_enabled"] = runtime.values.mqtt_enabled;
    settings["mqtt_host"] = runtime.values.mqtt_host;
    settings["mqtt_port"] = runtime.values.mqtt_port;
    settings["mqtt_client_id"] = runtime.values.mqtt_client_id;
    settings["mqtt_username"] = runtime.values.mqtt_username;
    settings["wifi_password_set"] = runtime.values.wifi_password[0] != 0;
    settings["mqtt_password_set"] = runtime.values.mqtt_password[0] != 0;
    const auto &target = state.pending ? state.trial : runtime.values;
    doc["reconnect_url"] = std::string("http://") + target.hostname + ".local/water/network";
    doc["reconnect_ssid"] = target.ssid;
    {
      esphome::LockGuard guard(mutex_);
      doc["request_id"] = network_request_id_;
      doc["result"] = network_result_;
      doc["action_message"] = network_message_;
    }
    std::string snapshot;
    serializeJson(doc, snapshot);
    esphome::LockGuard guard(mutex_);
    network_snapshot_.swap(snapshot);
    setup_active_ = runtime.setup_active;
  }

  bool take_command(ConfigCommand &command) {
    esphome::LockGuard guard(mutex_);
    if (!command_pending_) return false;
    command = command_;
    command_pending_ = false;
    return true;
  }

  void finish_command(uint32_t request_id, bool success, const char *message) {
    esphome::LockGuard guard(mutex_);
    if (request_id != command_.request_id) return;
    command_in_flight_ = false;
    command_result_ = success ? "applied" : "error";
    command_message_ = message;
  }

  void update_config(const Discovery &discovery, const MeterProfile &profile, uint64_t now_ms) {
    JsonDocument doc;
    doc["schema"] = 1;
    doc["radio_mode"] = "T1";
    doc["decoder"] = "Diehl IZAR / SAP PRIOS";
    doc["scan_started"] = discovery.started();
    doc["scanning"] = discovery.scanning(now_ms);
    doc["remaining_s"] = discovery.remaining_seconds(now_ms);
    doc["list_full"] = discovery.list_full();
    doc["selected"] = nullptr;
    if (profile.selected.valid()) identity_json_(doc["selected"].to<JsonObject>(), profile.selected);
    auto meters = doc["meters"].to<JsonArray>();
    for (const auto &meter : discovery.meters()) {
      if (!meter.identity.valid()) continue;
      auto item = meters.add<JsonObject>();
      identity_json_(item, meter.identity);
      item["rssi_dbm"] = meter.rssi_dbm;
      item["frames"] = meter.frames;
      item["age_s"] = (now_ms - meter.last_seen_ms) / 1000;
      item["supported"] = meter.supported;
      item["selectable"] = discovery.selectable(meter, now_ms);
      item["total_litres"] = nullptr;
      if (meter.supported) item["total_litres"] = meter.total_litres;
    }
    {
      esphome::LockGuard guard(mutex_);
      doc["request_id"] = command_.request_id;
      doc["result"] = command_result_;
      doc["message"] = command_message_;
    }
    std::string snapshot;
    serializeJson(doc, snapshot);
    esphome::LockGuard guard(mutex_);
    config_snapshot_.swap(snapshot);
  }

  void update(const History &history, const MonthlyHistory &monthly, uint32_t now, uint32_t today_key,
              bool meter_fresh, const char *timezone, uint32_t stale_after_s,
              JsonObjectConst live) {
    JsonDocument doc;
    doc["schema"] = 1;
    doc["timezone"] = timezone;
    doc["now"] = now;
    doc["last_reading_at"] = history.last_epoch();
    doc["meter_fresh"] = meter_fresh;
    doc["live"].set(live);
    const bool ended_without_reading = now > history.last_epoch() &&
        now - history.last_epoch() > stale_after_s;
    auto hours = doc["hours"].to<JsonArray>();
    for (const auto &bucket : history.hours()) {
      if (bucket.key == 0) continue;
      auto item = hours.add<JsonObject>();
      item["key"] = bucket.key;
      item["litres"] = bucket.litres;
      item["partial"] = bucket.partial || (ended_without_reading && now / 3600 != bucket.key &&
          bucket.key == history.last_epoch() / 3600);
    }
    auto days = doc["days"].to<JsonArray>();
    for (const auto &bucket : history.days()) {
      if (bucket.key == 0) continue;
      auto item = days.add<JsonObject>();
      item["key"] = bucket.key;
      item["litres"] = bucket.litres;
      item["partial"] = bucket.partial || (ended_without_reading && today_key != bucket.key &&
          bucket.key == history.last_date_key());
    }
    auto months = doc["months"].to<JsonArray>();
    for (const auto &bucket : monthly.months()) {
      if (!bucket.key) continue;
      auto item = months.add<JsonObject>();
      item["key"] = bucket.key; item["litres"] = bucket.litres;
      item["partial"] = bucket.partial || (ended_without_reading && today_key / 100 != bucket.key &&
          bucket.key == monthly.last_month());
    }
    std::string snapshot;
    serializeJson(doc, snapshot);
    esphome::LockGuard guard(mutex_);
    snapshot_.swap(snapshot);
  }

 private:
  static bool unsigned_number_(const std::string &text, uint32_t limit, uint32_t &number) {
    if (text.empty() || text.size() > 10) return false;
    uint64_t value = 0;
    for (char c : text) {
      if (c < '0' || c > '9') return false;
      value = value * 10 + c - '0';
      if (value > limit) return false;
    }
    number = value;
    return true;
  }

  void handle_restore_(AsyncWebServerRequest *request) {
    const auto type = request->get_header("Content-Type");
    if (!type.has_value() || type.value() != "application/json" || !request->contentLength() ||
        request->contentLength() > BACKUP_MAX_BYTES || restore_body_request_ != request ||
        restore_body_.size() != request->contentLength()) {
      restore_body_.clear(); restore_body_request_ = nullptr;
      request->send(400, "application/json", "{\"error\":\"Upload a complete JSON backup of at most 16 KiB\"}"); return;
    }
    // Do not deserialize or validate profiles on ESPHome's 4512-byte HTTP
    // stack. Queue the bounded upload for validation by the main task.
    uint32_t id = 0;
    {
      esphome::LockGuard guard(mutex_);
      if (!restore_in_flight_) {
        if (++restore_request_id_ == 0) ++restore_request_id_;
        id = restore_request_id_; restore_json_ = std::move(restore_body_);
        restore_pending_ = restore_in_flight_ = true;
        restore_result_ = "pending"; restore_message_ = "Validating backup on receiver";
      }
    }
    restore_body_.clear(); restore_body_request_ = nullptr;
    if (!id) { request->send(409, "application/json", "{\"error\":\"A restore is already pending\"}"); return; }
    request->send(request->beginResponse(200, "application/json", std::string("{\"request_id\":") + std::to_string(id) + "}"));
  }

  void handle_network_command_(AsyncWebServerRequest *request) {
    if (request->contentLength() > 4096) {
      request->send(400, "application/json", "{\"error\":\"Request too large\"}");
      return;
    }
    NetworkEdit edit;
    uint32_t port;
    if (!unsigned_number_(request->arg("revision"), UINT32_MAX, edit.revision) ||
        !unsigned_number_(request->arg("mqtt_port"), 65535, port) || port == 0 ||
        !password_edit(request->arg("wifi_password_mode"), edit.wifi_edit) ||
        !password_edit(request->arg("mqtt_password_mode"), edit.mqtt_edit)) {
      request->send(400, "application/json", "{\"error\":\"Invalid revision, port or password action\"}");
      return;
    }
    const auto enabled = request->arg("mqtt_enabled");
    if (enabled != "true" && enabled != "false") {
      request->send(400, "application/json", "{\"error\":\"Choose whether MQTT is enabled\"}");
      return;
    }
    edit.mqtt_enabled = enabled == "true";
    edit.port = port;
    edit.ssid = request->arg("ssid");
    edit.hostname = request->arg("hostname");
    edit.mqtt_host = request->arg("mqtt_host");
    edit.mqtt_client_id = request->arg("mqtt_client_id");
    edit.mqtt_username = request->arg("mqtt_username");
    if (edit.wifi_edit == PasswordEdit::REPLACE) edit.wifi_password = request->arg("wifi_password");
    if (edit.mqtt_edit == PasswordEdit::REPLACE) edit.mqtt_password = request->arg("mqtt_password");
    if (edit.ssid.size() > 32 || edit.hostname.size() > 31 || edit.mqtt_host.size() > 253 ||
        edit.mqtt_client_id.size() > 64 || edit.mqtt_username.size() > 128 ||
        edit.wifi_password.size() > 64 || edit.mqtt_password.size() > 256) {
      request->send(400, "application/json", "{\"error\":\"A network field exceeds its maximum length\"}");
      return;
    }
    uint32_t request_id = 0;
    {
      esphome::LockGuard guard(mutex_);
      if (!network_in_flight_) {
        if (++network_request_id_ == 0) ++network_request_id_;
        request_id = network_request_id_;
        network_edit_ = std::move(edit);
        network_command_pending_ = network_in_flight_ = true;
        network_result_ = "pending";
        network_message_ = "Waiting for receiver to validate settings";
      }
    }
    if (!request_id) {
      request->send(409, "application/json", "{\"error\":\"Another network change is pending\"}");
      return;
    }
    // ESPHome IDF maps unsupported status codes (including 202) to 500.
    // Acknowledge the queued request with 200; its result is polled separately.
    request->send(request->beginResponse(200, "application/json",
        std::string("{\"request_id\":") + std::to_string(request_id) + "}"));
  }

  static void identity_json_(JsonObject object, const MeterIdentity &identity) {
    object["key"] = identity.key();
    object["id"] = identity.id_text();
    object["manufacturer"] = identity.manufacturer_text();
    object["version"] = identity.version;
    object["device_type"] = identity.device_type;
  }

  void handle_config_command_(AsyncWebServerRequest *request) {
    if (request->contentLength() > 256) {
      request->send(400, "application/json", "{\"error\":\"Request too large\"}");
      return;
    }
    ConfigCommand command;
    const auto action = request->arg("action");
    if (action == "start_scan") command.action = ConfigAction::START_SCAN;
    else if (action == "stop_scan") command.action = ConfigAction::STOP_SCAN;
    else if (action == "select_meter" && MeterIdentity::parse_key(request->arg("key"), command.meter) &&
        (request->arg("current") == "none" || MeterIdentity::parse_key(request->arg("current"), command.expected_previous)))
      command.action = ConfigAction::SELECT_METER;
    else {
      request->send(400, "application/json", "{\"error\":\"Invalid configuration action or meter identity\"}");
      return;
    }
    bool busy = false;
    {
      esphome::LockGuard guard(mutex_);
      busy = command_in_flight_;
      if (!busy) {
        command.request_id = command_.request_id + 1;
        if (command.request_id == 0) command.request_id = 1;
        command_ = command;
        command_pending_ = command_in_flight_ = true;
        command_result_ = "pending";
        command_message_ = "Waiting for device to apply action";
      }
    }
    if (busy) {
      request->send(409, "application/json", "{\"error\":\"Another configuration action is pending\"}");
      return;
    }
    // Use a supported status code; 202 is translated to 500 by ESPHome IDF.
    const std::string reply = "{\"request_id\":" + std::to_string(command.request_id) + "}";
    request->send(request->beginResponse(200, "application/json", reply));
  }

  bool backups_ready_{false}, backup_has_meter_{false};
  std::string consumption_backup_{"{}"}, configuration_backup_{"{}"};
  std::string backup_status_{"{\"schema\":1,\"ready\":false}"};
  std::string restore_body_;
  AsyncWebServerRequest *restore_body_request_{nullptr};
  std::string restore_json_;
  uint32_t restore_request_id_{0};
  bool restore_pending_{false}, restore_in_flight_{false};
  std::string restore_result_{"idle"}, restore_message_;
  mutable esphome::Mutex mutex_;
  std::string snapshot_{"{\"schema\":1,\"now\":0,\"last_reading_at\":0,\"hours\":[],\"days\":[]}"};
  std::string config_snapshot_{"{\"schema\":1,\"selected\":null,\"scanning\":false,\"meters\":[]}"};
  ConfigCommand command_{};
  bool command_pending_{false};
  bool command_in_flight_{false};
  std::string command_result_{"idle"};
  std::string command_message_;
  std::string network_snapshot_{"{\"schema\":1,\"ready\":false,\"settings\":{}}"};
  NetworkEdit network_edit_{};
  uint32_t network_request_id_{0};
  bool network_command_pending_{false}, network_in_flight_{false};
  std::string network_result_{"idle"}, network_message_;
  bool setup_active_{false};
};

inline HistoryWebHandler &history_web() {
  static HistoryWebHandler handler;
  return handler;
}

}  // namespace water
