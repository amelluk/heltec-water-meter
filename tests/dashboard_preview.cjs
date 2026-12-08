// Local UI fixture only. No radio, real readings, or device storage is used.
// Run: node tests/dashboard_preview.cjs
const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
const root = path.resolve(__dirname, "..");
const screenshotPreview = process.argv.includes("--screenshots");
const noBanner = process.argv.includes("--no-banner");
const setupPreview = process.argv.includes("--setup");
let started = 0, stopped = false, requestId = 0, message = "", selected = null;
let networkRequestId = 0, networkRevision = 1, networkSavedAt = 0, networkApplied = false;
let networkSettings = { mqtt_enabled: true, ssid: "Sample Wi-Fi", hostname: "water-receiver", mqtt_host: "broker.example", mqtt_port: 1883,
  mqtt_client_id: "", mqtt_username: "sample-user", wifi_password_set: true, mqtt_password_set: true };
let networkTrial = null;
function network() {
  const elapsed = networkSavedAt ? Date.now() - networkSavedAt : 0;
  if (networkSavedAt && elapsed >= 4000 && !networkApplied) {
    networkSettings = networkTrial; networkTrial = null; networkApplied = true; networkRequestId = 0;
  }
  return { schema: 1, revision: networkRevision, ready: true,
    phase: networkSavedAt && elapsed < 4000 ? "restarting" : networkSavedAt && elapsed < 8000 ? "testing" : "ready",
    message: networkSavedAt && elapsed < 8000 ? "SAMPLE: testing network connection" : "Network settings are active.",
    setup_ap: { active: setupPreview && !networkApplied, ssid: "WaterMeter-AABBCC",
      url: "http://192.168.4.1/water/network", password_on_oled: true },
    wifi_connected: !setupPreview || networkApplied, mqtt_connected: networkSettings.mqtt_enabled && (!setupPreview || networkApplied),
    ip_address: setupPreview && !networkApplied ? "0.0.0.0" : "192.0.2.10", effective_client_id: "water-receiver-001122334455",
    settings: networkSettings, reconnect_ssid: (networkTrial || networkSettings).ssid,
    reconnect_url: `http://${(networkTrial || networkSettings).hostname}.local/water/network`,
    request_id: networkRequestId, result: networkRequestId ? "applied" : "idle", action_message: "SAMPLE: network settings saved. Receiver restarting." };
}
const identities = [
  { key: "4C30-001234AB-58-04", id: "001234AB", manufacturer: "SAP", version: 88, device_type: 4, supported: true, selectable: true, total_litres: 123456, rssi_dbm: -42 },
  { key: "4C30-001234AC-58-04", id: "001234AC", manufacturer: "SAP", version: 88, device_type: 4, supported: true, selectable: true, total_litres: 654321, rssi_dbm: -69 },
  { key: "2C2D-AA551122-01-07", id: "AA551122", manufacturer: "KAM", version: 1, device_type: 7, supported: false, selectable: false, total_litres: null, rssi_dbm: -76 },
];
if (process.argv.includes("--selected") || screenshotPreview) selected = identities[0];
if (screenshotPreview) { started = Date.now() - 91000; stopped = true; }
let restoredBackup = null, restoreRequestId = 0;
function consumptionExport() {
  if (restoredBackup) return restoredBackup;
  const epoch = Math.floor(Date.now() / 1000) - 4, hour = Math.floor(epoch / 3600);
  const parts = Object.fromEntries(new Intl.DateTimeFormat("en-GB", { timeZone: "Europe/London", year: "numeric", month: "2-digit", day: "2-digit" }).formatToParts(new Date(epoch * 1000)).map(p => [p.type, p.value]));
  const date = Number(parts.year + parts.month + parts.day);
  const doy = Math.floor((Date.UTC(+parts.year, +parts.month - 1, +parts.day) - Date.UTC(+parts.year, 0, 1)) / 86400000) + 1;
  return { format: "water-consumption", version: 2, timezone: "Europe/London", meter: selected?.key || "",
    consumption: { day_litres: 18, hour_litres: 3, last_total: selected?.total_litres || 0,
      last_epoch: epoch, day_key: +parts.year * 1000 + doy, hour_key: hour, initialised: true, day_partial: true, hour_partial: true },
    monthly: { initialised: true, last_total: selected?.total_litres || 0, last_epoch: epoch,
      last_month: Math.floor(date / 100), months: [{ slot: +parts.month - 1, key: Math.floor(date / 100), litres: 18, partial: true }] },
    history: { last_epoch: epoch, last_date: date, next_day: 1,
      hours: [{ slot: hour % 48, key: hour, litres: 3, partial: true }], days: [{ slot: 0, key: date, litres: 18, partial: true }] } };
}
const configuration = () => ({
  schema: 1, radio_mode: "T1", decoder: "Diehl IZAR / SAP PRIOS", selected,
  scan_started: started > 0, scanning: started > 0 && !stopped && Date.now() - started < 90000,
  remaining_s: started ? Math.max(0, Math.ceil((90000 - (Date.now() - started)) / 1000)) : 0,
  meters: started ? identities.map((meter) => ({ ...meter, frames: 3, age_s: 4 })) : [],
  request_id: requestId, result: requestId ? "applied" : "idle", message,
});
const history = () => {
  const now = Math.floor(Date.now() / 1000);
  return { schema: 1, timezone: "Europe/London", now, last_reading_at: selected ? now - 4 : 0,
    meter_fresh: Boolean(selected),
    hours: screenshotPreview ? Array.from({ length: 24 }, (_, i) => ({
      key: Math.floor(now / 3600) - 23 + i,
      litres: [0, 1, 0, 0, 2, 0, 4, 18, 36, 9, 7, 12, 4, 3, 22, 15, 6, 28, 13, 11, 7, 9, 5, 8][i], partial: i === 0,
    })) : [],
    days: screenshotPreview ? Array.from({ length: 7 }, (_, i) => {
      const date = new Date((now - (6 - i) * 86400) * 1000);
      return { key: date.getUTCFullYear() * 10000 + (date.getUTCMonth() + 1) * 100 + date.getUTCDate(),
        litres: [216, 189, 242, 175, 268, 207, 184][i], partial: i === 0 };
    }) : [],
    months: screenshotPreview ? Array.from({ length: 12 }, (_, i) => {
      const date = new Date(now * 1000); date.setUTCDate(1); date.setUTCMonth(date.getUTCMonth() - 11 + i);
      return { key: date.getUTCFullYear() * 100 + date.getUTCMonth() + 1,
        litres: [4120, 3890, 4510, 4320, 5080, 4750, 5210, 4960, 4530, 4180, 4620, 4870][i], partial: i === 0 };
    }) : [], live: {
      meter_id: selected?.id || null, status: selected ? "fresh" : "unconfigured",
      today_litres: selected ? (screenshotPreview ? 184 : 18) : null, hour_litres: selected ? (screenshotPreview ? 8 : 3) : null,
      total_m3: selected ? selected.total_litres / 1000 : null,
      previous_month_litres: selected ? 1234 : null, day_partial: !screenshotPreview, hour_partial: !screenshotPreview,
      today_coverage: "Waiting for meter", hour_coverage: "Waiting for meter",
      reception_age_s: selected ? 4 : null, meter_rssi_dbm: selected?.rssi_dbm || null,
      battery_years: selected ? 8.5 : null,
      last_reception_utc: selected ? new Date((now - 4) * 1000).toISOString() : "No reception yet",
      firmware: "SAMPLE FIRMWARE · local UI fixture", uptime: "2h 4m", ip_address: "192.0.2.10",
      wifi_dbm: -61, reset_reason: "Software reset", clock_sync: "SNTP; last sync 1 min ago", mqtt_connected: true,
    } };
};
http.createServer((req, res) => {
  res.setHeader("Cache-Control", "no-store");
  if (req.url === "/" && setupPreview && !networkApplied) {
    res.writeHead(302, { Location: "/water/network" }); res.end(); return;
  }
  const reply = (code, data) => { res.writeHead(code, { "Content-Type": "application/json" }); res.end(JSON.stringify(data)); };
  if (req.method === "POST" && req.url === "/water/restore-consumption") {
    let body = "";
    req.on("data", chunk => { if (body.length <= 16384) body += chunk; });
    req.on("end", () => {
      try {
        if (body.length > 16384) return reply(400, { error: "Backup must be at most 16 KiB" });
        const data = JSON.parse(body);
        const preview = require("../web/consumption-graphs.js").backupPreview(data);
        if (selected && selected.key !== preview.meter) return reply(400, { error: "Backup belongs to a different meter" });
        restoredBackup = data;
        console.log("Sample UI action: consumption restored (fixture only)");
        reply(200, { request_id: ++restoreRequestId });
      } catch (e) { reply(400, { error: e.message }); }
    });
    return;
  }
  if (req.url === "/water/backup-status") {
    const backup = consumptionExport();
    return reply(200, { schema: 1, ready: true, meter: selected?.key || "", last_reading_at: selected ? backup.history.last_epoch : 0,
      hours: selected ? backup.history.hours.length : 0, days: selected ? backup.history.days.length : 0,
      months: selected ? (backup.monthly?.months.length || 0) : 0,
      request_id: restoreRequestId, result: restoreRequestId ? "applied" : "idle", message: "SAMPLE: consumption and history restored and saved." });
  }
  if (req.url === "/water/export-consumption") {
    if (!selected) return reply(409, { error: "Select a meter first" });
    res.setHeader("Content-Disposition", "attachment; filename=water-consumption.json");
    return reply(200, consumptionExport());
  }
  if (req.url === "/water/export-configuration") {
    res.setHeader("Content-Disposition", "attachment; filename=water-configuration.json");
    return reply(200, { format: "water-configuration", version: 1, passwords_included: false,
      meter: selected?.key || "", timezone: "Europe/London", radio_mode: "T1", network: networkSettings });
  }
  if (req.method === "POST" && req.url === "/water/network-settings") {
    let body = "";
    req.on("data", (chunk) => { body += chunk; });
    req.on("end", () => {
      const form = new URLSearchParams(body);
      if (Number(form.get("revision")) !== networkRevision) return reply(409, { error: "Settings changed; reload first" });
      networkTrial = { ...networkSettings, mqtt_enabled: form.get("mqtt_enabled") === "true" };
      for (const key of ["ssid", "hostname", "mqtt_host", "mqtt_client_id", "mqtt_username"]) networkTrial[key] = form.get(key);
      networkTrial.mqtt_port = Number(form.get("mqtt_port"));
      for (const kind of ["wifi", "mqtt"]) {
        const mode = form.get(`${kind}_password_mode`);
        if (mode === "replace") {
          if (!form.get(`${kind}_password`)) return reply(400, { error: "Enter a replacement password" });
          networkTrial[`${kind}_password_set`] = true;
        } else if (mode === "clear") networkTrial[`${kind}_password_set`] = false;
        else if (mode !== "keep") return reply(400, { error: "Invalid password action" });
      }
      // The preview stores only password-presence flags, never submitted values.
      ++networkRevision; networkSavedAt = Date.now(); networkApplied = false;
      console.log("Sample UI action: network settings saved (password values omitted)");
      reply(200, { request_id: ++networkRequestId });
    });
    return;
  }
  if (req.method === "POST" && req.url === "/water/configuration") {
    let body = "";
    req.on("data", (chunk) => { body += chunk; });
    req.on("end", () => {
      const form = new URLSearchParams(body);
      const action = form.get("action");
      if (action === "start_scan") { started = Date.now(); stopped = false; message = "Scan started. Listening for meter broadcasts."; }
      else if (action === "stop_scan") { stopped = true; message = "Scan stopped. Discovered meters remain available for selection."; }
      else if (action === "select_meter") {
        const candidate = identities.find((meter) => meter.key === form.get("key"));
        if (!started || !candidate?.selectable) return reply(400, { error: "Unsupported or undiscovered meter" });
        if (form.get("current") !== (selected?.key || "none")) return reply(409, { error: "Selection changed; refresh and review again" });
        selected = candidate; message = "Meter selection saved. Waiting for its next reading.";
      } else return reply(400, { error: "Invalid action" });
      console.log("Sample UI action:", action, action === "select_meter" ? selected.key : "");
      reply(200, { request_id: ++requestId });
    });
    return;
  }
  if (req.url === "/water/configuration") return reply(200, configuration());
  if (req.url === "/water/network-settings") return reply(200, network());
  if (req.url === "/water/history") return reply(200, history());
  if (req.url === "/0.js" || req.url === "/0.css") {
    res.setHeader("Content-Type", req.url.endsWith("js") ? "text/javascript" : "text/css");
    return res.end(fs.readFileSync(path.join(root, "web", req.url.endsWith("js") ? "consumption-graphs.js" : "dashboard.css")));
  }
  if (["/", "/water/config", "/water/graphs", "/water/network", "/water/export"].includes(req.url)) {
    res.setHeader("Content-Type", "text/html");
    const banner = noBanner ? "" : '<style>body::before{content:"LOCAL PREVIEW — SAMPLE DATA";display:block;text-align:center;background:#fff3dc;color:#805414;padding:5px;font:11px system-ui}</style>';
    return res.end('<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>Sample dashboard</title><link rel=stylesheet href=/0.css>' + banner + '<body><esp-app></esp-app><script type=module src=/0.js></script></body></html>');
  }
  res.writeHead(404); res.end();
}).listen(8765, "127.0.0.1", () => console.log("Sample-data dashboard: http://127.0.0.1:8765/water/config"));
