const assert = require("node:assert/strict");
const { buildSeries, description, formatValue, overviewModel, configurationModel, selectionNeedsReset, networkModel, refreshPolicy, backupPreview } = require("../web/consumption-graphs.js");

assert.deepEqual(buildSeries({}).hours, []);
const now = 1796774404; // 9 December 2026 00:00:04 GMT.
const hour = Math.floor(now / 3600);
const data = {
  schema: 1, now, timezone: "Europe/London", last_reading_at: now,
  hours: [{ key: hour, litres: 0, partial: true }, { key: hour - 1, litres: 42, partial: false }],
  days: [{ key: 20261209, litres: 0, partial: true }, { key: 20261208, litres: 123, partial: false }],
};
const series = buildSeries(data);
assert.equal(series.hours.length, 24);
assert.equal(series.days.length, 7);
assert.equal(series.hours.at(-1).value, 0); // Observed zero is not missing.
assert.equal(series.hours.at(-2).value, 42);
assert.equal(series.hours.at(-3).value, null);
assert.equal(series.days.at(-1).key, 20261209);
assert.equal(series.days.at(-2).value, 123);
assert.equal(series.days.at(-3).value, null);
assert.match(description(series.hours.at(-1)), /in progress, partial coverage/);
assert.match(description(series.hours.at(-3)), /no data/);
assert.equal(buildSeries({ ...data, now: 0 }).anchor, now); // Restored history before clock sync.

// The local current day must come from the device's configured timezone,
// independent of the browser/Node host timezone. Summer midnight is 23:00 UTC.
const summer = buildSeries({ ...data, now: Date.parse("2026-07-01T23:30:00Z") / 1000 });
assert.equal(summer.days.at(-1).key, 20260702);
const newYear = buildSeries({ ...data, now: Date.parse("2027-01-01T00:10:00Z") / 1000 });
assert.equal(newYear.days.at(-2).key, 20261231);
const leap = buildSeries({ ...data, now: Date.parse("2028-03-01T00:10:00Z") / 1000 });
assert.equal(leap.days.at(-2).key, 20280229);

const autumn = buildSeries({ ...data, now: 1792890004 });
assert.equal(autumn.hours.at(-1).label, "01:00");
assert.equal(autumn.hours.at(-2).label, "01:00");
assert.notEqual(autumn.hours.at(-1).fullLabel, autumn.hours.at(-2).fullLabel);
assert.notEqual(autumn.hours.at(-1).key, autumn.hours.at(-2).key);
const spring = buildSeries({ ...data, now: 1774746004 });
assert.equal(spring.hours.at(-1).label, "02:00");
assert.equal(spring.hours.at(-2).label, "00:00");
const invalid = buildSeries({ ...data, hours: [{ key: hour, litres: -1 }] });
assert.equal(invalid.hours.at(-1).value, null);

// The shared overview must distinguish real zero readings from unknown values
// and use exactly the same units/coverage labels on both pages.
assert.equal(formatValue(null), "—");
assert.equal(formatValue(undefined), "—");
assert.equal(formatValue(NaN), "—");
assert.equal(formatValue(0), "0");
assert.equal(formatValue(12.345, 3), "12.345");
assert.equal(overviewModel({}).metrics[0].value, "—");
assert.equal(overviewModel({}).reception.at(-1)[1], "—");
const live = overviewModel({ live: {
  status: "fresh", meter_id: "21909507", today_litres: 0, hour_litres: 4,
  total_m3: 123.456, previous_month_litres: 1234,
  day_partial: true, hour_partial: false, mqtt_connected: false,
  wifi_dbm: -61, meter_rssi_dbm: -37, battery_years: 8.5,
} });
assert.equal(live.status.label, "Live readings");
assert.equal(live.metrics[0].value, "0");
assert.equal(live.metrics[0].note, "Partial period");
assert.equal(live.metrics[1].note, "Current calendar hour");
assert.equal(live.metrics[2].unit, "m³");
assert.equal(live.metrics[2].value, "123.456");
assert.equal(live.metrics[3].value, "1,234");
assert.equal(live.reception.at(-1)[1], "Disconnected");
assert.equal(live.device.find(([key]) => key === "Wi-Fi strength")[1], "-61 dBm");
assert.equal(overviewModel({ live: { status: "stale" } }).status.tone, "warning");
assert.equal(overviewModel({ live: { today_litres: null, today_coverage: "Waiting for clock" } }).metrics[0].note, "Waiting for clock");
assert.equal(overviewModel({ live: { status: "unconfigured" } }).status.label, "Choose a meter");
const configured = configurationModel({ selected: null, scanning: true, remaining_s: 82, meters: [
  { key: "4C30-001234AC-58-04", supported: false },
  { key: "4C30-001234AB-58-04", supported: true },
  { key: "<script>", supported: true },
] });
assert.equal(configured.meters.length, 2);
assert.equal(configured.meters[0].key, "4C30-001234AB-58-04");
assert.equal(configured.scanning, true);
assert.equal(configured.remaining, 82);
assert.equal(configurationModel({ remaining_s: -1 }).remaining, 0);
assert.equal(selectionNeedsReset(null, "4C30-001234AB-58-04"), false);
assert.equal(selectionNeedsReset({ key: "4C30-001234AB-58-04" }, "4C30-001234AB-58-04"), false);
assert.equal(selectionNeedsReset({ key: "4C30-001234AB-58-04" }, "4C30-001234AC-58-04"), true);
const network = networkModel({ schema: 1, revision: 4, ready: true, phase: "ready",
  reconnect_url: "http://water-receiver.local/water/network", settings: {
    ssid: "Sample Wi-Fi", hostname: "water-receiver", mqtt_host: "192.0.2.20", mqtt_port: 1884,
    mqtt_client_id: "", mqtt_username: "sample-user", wifi_password_set: true, mqtt_password_set: true,
    wifi_password: "SHOULD-NOT-BE-USED", mqtt_password: "SHOULD-NOT-BE-USED",
  } });
assert.equal(network.settings.mqtt_port, 1884);
assert.equal(network.settings.mqtt_client_id, "");
assert.equal(network.settings.wifi_password_set, true);
assert.equal(network.reconnectUrl, "http://water-receiver.local/water/network");
assert.equal(JSON.stringify(network).includes("SHOULD-NOT-BE-USED"), false);
assert.equal(networkModel({ reconnect_url: "javascript:alert(1)" }).reconnectUrl, "");
assert.equal(networkModel({ reconnect_url: "http://elsewhere.example/water/network" }).reconnectUrl, "");
const setup = networkModel({ setup_ap: { active: true, ssid: "WaterMeter-AABBCC",
  url: "http://192.168.4.1/water/network", password: "SHOULD-NOT-BE-USED" } });
assert.equal(setup.setupActive, true);
assert.equal(setup.setupSsid, "WaterMeter-AABBCC");
assert.equal(setup.setupUrl, "http://192.168.4.1/water/network");
assert.equal(JSON.stringify(setup).includes("SHOULD-NOT-BE-USED"), false);
assert.equal(networkModel({}).setupActive, false);
assert.equal(networkModel({ setup_ap: { url: "javascript:alert(1)" } }).setupUrl, "");
assert.equal(networkModel({}).settings.mqtt_enabled, true);
assert.equal(networkModel({ settings: { mqtt_enabled: false } }).settings.mqtt_enabled, false);
assert.equal(overviewModel({ live: { mqtt_enabled: false, mqtt_connected: false } }).reception.at(-1)[1], "Disabled");
assert.deepEqual(refreshPolicy("configuration"), { path: "/water/configuration", seconds: 30 });
assert.deepEqual(refreshPolicy("configuration", { scanning: true }), { path: "/water/configuration", seconds: 2 });
assert.equal(refreshPolicy("configuration", { busy: true }).seconds, 2);
assert.deepEqual(refreshPolicy("network"), { path: "/water/network-settings", seconds: 30 });
for (const phase of ["testing", "restarting"]) assert.equal(refreshPolicy("network", { phase }).seconds, 2);
assert.equal(refreshPolicy("network", { busy: true }).seconds, 2);
assert.equal(refreshPolicy("network", { phase: "ready" }).seconds, 30);
assert.deepEqual(refreshPolicy("overview"), { path: "/water/history", seconds: 10 });
assert.deepEqual(refreshPolicy("graphs"), { path: "/water/history", seconds: 30 });
const savedUsage = overviewModel({ live: { status: "waiting", today_litres: 271, hour_litres: 12 } });
assert.equal(savedUsage.metrics[0].value, "271");
assert.equal(savedUsage.metrics[0].note, "Saved; waiting for meter");
assert.equal(savedUsage.metrics[1].value, "12");
assert.deepEqual(refreshPolicy("export"), { path: "/water/backup-status", seconds: 30 });
assert.equal(refreshPolicy("export", { busy: true }).seconds, 2);
const previewBackup = { format: "water-consumption", version: 1, meter: "4C30-001234AB-58-04", consumption: {}, history: { hours: [], days: [], last_epoch: 0 } };
assert.deepEqual(backupPreview(previewBackup), { meter: previewBackup.meter, hours: 0, days: 0, months: 0, epoch: 0 });
assert.throws(() => backupPreview({ ...previewBackup, format: "water-configuration" }));
assert.throws(() => backupPreview({ ...previewBackup, version: 3 }));
assert.throws(() => backupPreview({ ...previewBackup, meter: "<script>" }));
assert.throws(() => backupPreview({ ...previewBackup, history: { hours: Array(49), days: [] } }));
assert.equal(buildSeries({}).months.length, 0);
const monthSeries = buildSeries({ now, months: [{ key: 202612, litres: 1234, partial: true }] }).months;
assert.equal(monthSeries.length, 12);
assert.equal(monthSeries[0].key, 202601);
assert.equal(monthSeries.at(-1).key, 202612);
assert.equal(monthSeries.at(-1).value, 1234);
assert.equal(monthSeries.at(-1).current, true);
assert.equal(monthSeries[0].value, null);
const january = buildSeries({ now: Date.UTC(2027, 0, 1) / 1000 }).months;
assert.equal(january[0].key, 202602);
assert.equal(january.at(-1).key, 202701);
console.log("Dashboard data, refresh and backup-preview checks passed");
