/* Shared water-meter dashboard and history interface. All assets are local. */
(() => {
  "use strict";

  function buildSeries(data) {
    const anchor = Number(data.now || data.last_reading_at || 0);
    const timezone = data.timezone || "Europe/London";
    if (!Number.isFinite(anchor) || anchor <= 0) return { hours: [], days: [], months: [], anchor: 0, timezone };
    const map = (items) => new Map((items || [])
      .filter((item) => Number.isSafeInteger(item.key) && Number.isSafeInteger(item.litres) && item.litres >= 0)
      .map((item) => [item.key, item]));
    const hours = map(data.hours);
    const days = map(data.days);
    const months = map(data.months);
    const shortHour = new Intl.DateTimeFormat("en-GB", { timeZone: timezone, hour: "2-digit", minute: "2-digit" });
    const fullHour = new Intl.DateTimeFormat("en-GB", {
      timeZone: timezone, day: "numeric", month: "short", hour: "2-digit", minute: "2-digit", timeZoneName: "short",
    });
    const currentHour = Math.floor(anchor / 3600);
    const makePoint = (key, label, fullLabel, bucket, current) => ({
      key, label, fullLabel, current, value: bucket ? bucket.litres : null, partial: Boolean(bucket?.partial),
    });
    const hourly = Array.from({ length: 24 }, (_, index) => {
      const key = currentHour - 23 + index;
      const date = new Date(key * 3600000);
      return makePoint(key, shortHour.format(date), fullHour.format(date), hours.get(key), index === 23);
    });
    // Calendar dates are advanced in UTC after extracting the local date. This
    // avoids assuming that a UK day is always 24 hours long at DST boundaries.
    const parts = new Intl.DateTimeFormat("en-GB", {
      timeZone: timezone, year: "numeric", month: "2-digit", day: "2-digit",
    }).formatToParts(new Date(anchor * 1000));
    const part = (type) => Number(parts.find((p) => p.type === type).value);
    const today = Date.UTC(part("year"), part("month") - 1, part("day"));
    const dateLabel = new Intl.DateTimeFormat("en-GB", { timeZone: "UTC", day: "numeric", month: "short" });
    const daily = Array.from({ length: 7 }, (_, index) => {
      const date = new Date(today - (6 - index) * 86400000);
      const key = date.getUTCFullYear() * 10000 + (date.getUTCMonth() + 1) * 100 + date.getUTCDate();
      return makePoint(key, dateLabel.format(date), dateLabel.format(date), days.get(key), index === 6);
    });
    const monthLabel = new Intl.DateTimeFormat("en-GB", { timeZone: "UTC", month: "short" });
    const fullMonth = new Intl.DateTimeFormat("en-GB", { timeZone: "UTC", month: "long", year: "numeric" });
    const monthly = Array.from({ length: 12 }, (_, index) => {
      const date = new Date(Date.UTC(part("year"), part("month") - 12 + index, 1));
      const key = date.getUTCFullYear() * 100 + date.getUTCMonth() + 1;
      return makePoint(key, monthLabel.format(date), fullMonth.format(date), months.get(key), index === 11);
    });
    return { hours: hourly, days: daily, months: monthly, anchor, timezone };
  }

  function description(point) {
    if (point.value === null) return `${point.fullLabel}: no data`;
    const flags = [point.current && "in progress", point.partial && "partial coverage"].filter(Boolean);
    return `${point.fullLabel}: ${point.value.toLocaleString("en-GB")} L${flags.length ? ` (${flags.join(", ")})` : ""}`;
  }

  const isNumber = (value) => typeof value === "number" && Number.isFinite(value);
  function formatValue(value, decimals = 0) {
    return isNumber(value) ? value.toLocaleString("en-GB", {
      minimumFractionDigits: decimals, maximumFractionDigits: decimals,
    }) : "—";
  }
  function overviewModel(data) {
    const live = data.live || {};
    const status = {
      fresh: { label: "Live readings", tone: "good" },
      stale: { label: "Readings stale", tone: "warning" },
      waiting: { label: "Waiting for meter", tone: "warning" },
      unconfigured: { label: "Choose a meter", tone: "warning" },
    }[live.status] || { label: "Waiting for meter", tone: "warning" };
    const note = (value, partial, coverage, normal) => live.status === "waiting" && isNumber(value)
      ? "Saved; waiting for meter" : !isNumber(value)
      ? (coverage || "Waiting for readings") : partial ? "Partial period" : normal;
    const text = (value) => typeof value === "string" && value.trim() ? value : "—";
    return {
      status,
      meterId: text(live.meter_id),
      metrics: [
        { id: "today", value: formatValue(live.today_litres), unit: "L", note: note(live.today_litres, live.day_partial, live.today_coverage, "Since midnight"), partial: live.day_partial === true },
        { id: "hour", value: formatValue(live.hour_litres), unit: "L", note: note(live.hour_litres, live.hour_partial, live.hour_coverage, "Current calendar hour"), partial: live.hour_partial === true },
        { id: "total", value: formatValue(live.total_m3, 3), unit: "m³", note: "Cumulative meter reading" },
        { id: "month", value: formatValue(live.previous_month_litres), unit: "L", note: "Reported by the meter" },
      ],
      reception: [
        ["Reading status", status.label],
        ["Last reception (UTC)", text(live.last_reception_utc)],
        ["Reception age", isNumber(live.reception_age_s) ? `${formatValue(live.reception_age_s)} seconds` : "—"],
        ["Meter signal", isNumber(live.meter_rssi_dbm) ? `${formatValue(live.meter_rssi_dbm)} dBm` : "—"],
        ["Battery remaining", isNumber(live.battery_years) ? `${formatValue(live.battery_years, 1)} years` : "—"],
        ["MQTT connection", live.mqtt_enabled === false ? "Disabled" : typeof live.mqtt_connected === "boolean" ? (live.mqtt_connected ? "Connected" : "Disconnected") : "—"],
      ],
      device: [
        ["Firmware version", text(live.firmware)],
        ["Uptime", text(live.uptime)],
        ["IP address", text(live.ip_address)],
        ["Wi-Fi strength", isNumber(live.wifi_dbm) ? `${formatValue(live.wifi_dbm)} dBm` : "—"],
        ["Last restart", text(live.reset_reason)],
        ["Clock sync", text(live.clock_sync)],
      ],
    };
  }

  function configurationModel(data) {
    const meters = (Array.isArray(data.meters) ? data.meters : [])
      .filter((meter) => typeof meter.key === "string" && /^[0-9a-f]{4}-[0-9a-f]{8}-[0-9a-f]{2}-[0-9a-f]{2}$/i.test(meter.key))
      .slice().sort((a, b) => Number(Boolean(b.supported)) - Number(Boolean(a.supported)) || a.key.localeCompare(b.key));
    return { selected: data.selected || null, meters, scanning: data.scanning === true,
      remaining: Math.max(0, Number(data.remaining_s) || 0), started: data.scan_started === true };
  }
  const selectionNeedsReset = (selected, key) => Boolean(selected && selected.key !== key);

  function networkModel(data) {
    const settings = data.settings || {};
    const text = (value) => typeof value === "string" ? value : "";
    const reconnect = text(data.reconnect_url);
    return {
      revision: Number.isInteger(data.revision) ? data.revision : 0,
      ready: data.ready === true, phase: text(data.phase) || "loading", message: text(data.message),
      wifiConnected: data.wifi_connected === true, mqttConnected: data.mqtt_connected === true,
      ip: text(data.ip_address), effectiveClientId: text(data.effective_client_id),
      reconnectSsid: text(data.reconnect_ssid),
      setupActive: data.setup_ap?.active === true,
      setupSsid: text(data.setup_ap?.ssid),
      setupUrl: data.setup_ap?.url === "http://192.168.4.1/water/network" ? data.setup_ap.url : "",
      reconnectUrl: /^http:\/\/[a-z0-9](?:[a-z0-9-]{0,29}[a-z0-9])?\.local\/water\/network$/.test(reconnect) ? reconnect : "",
      settings: {
        mqtt_enabled: settings.mqtt_enabled !== false,
        ssid: text(settings.ssid), hostname: text(settings.hostname), mqtt_host: text(settings.mqtt_host),
        mqtt_port: Number.isInteger(settings.mqtt_port) ? settings.mqtt_port : 1883,
        mqtt_client_id: text(settings.mqtt_client_id), mqtt_username: text(settings.mqtt_username),
        wifi_password_set: settings.wifi_password_set === true, mqtt_password_set: settings.mqtt_password_set === true,
      },
    };
  }

  function backupPreview(data) {
    if (data?.format !== "water-consumption" || ![1, 2].includes(data.version) ||
        !/^[0-9A-F]{4}-[0-9A-F]{8}-[0-9A-F]{2}-[0-9A-F]{2}$/i.test(data.meter || "") ||
        !data.consumption || !Array.isArray(data.history?.hours) || !Array.isArray(data.history?.days) ||
        data.history.hours.length > 48 || data.history.days.length > 14 ||
        (data.version === 2 && (!Array.isArray(data.monthly?.months) || data.monthly.months.length > 12)))
      throw new Error("Choose a supported consumption JSON backup. Configuration exports cannot be restored here.");
    return { meter: data.meter, epoch: data.history.last_epoch || 0,
      hours: data.history.hours.length, days: data.history.days.length, months: data.monthly?.months?.length || 0 };
  }

  function refreshPolicy(page, state = {}) {
    if (page === "export") return { path: "/water/backup-status", seconds: state.busy ? 2 : 30 };
    if (page === "configuration") return { path: "/water/configuration", seconds: state.scanning || state.busy ? 2 : 30 };
    if (page === "network") return { path: "/water/network-settings", seconds: state.busy || ["testing", "restarting"].includes(state.phase) ? 2 : 30 };
    return { path: "/water/history", seconds: page === "graphs" ? 30 : 10 };
  }

  if (typeof module !== "undefined" && module.exports) module.exports = { buildSeries, description, formatValue, overviewModel, configurationModel, selectionNeedsReset, networkModel, refreshPolicy, backupPreview };
  if (typeof document === "undefined") return;

  // The same embedded frontend is served at both URLs. No hosted ESPHome UI or
  // third-party assets are needed; the normal entity REST API remains available.
  const exportPage = location.pathname.replace(/\/$/, "") === "/water/export";
  const graphsPage = location.pathname.replace(/\/$/, "") === "/water/graphs";
  const configPage = location.pathname.replace(/\/$/, "") === "/water/config";
  const networkPage = location.pathname.replace(/\/$/, "") === "/water/network";
  document.title = `${exportPage ? "Export" : networkPage ? "Network" : configPage ? "Configuration" : graphsPage ? "Consumption" : "Overview"} · Water monitor`;
  if (!document.querySelector('meta[name="viewport"]')) {
    const viewport = document.createElement("meta");
    viewport.name = "viewport"; viewport.content = "width=device-width, initial-scale=1";
    document.head.append(viewport);
  }
  document.querySelector("esp-app")?.remove();
  const root = document.createElement("div");
  root.className = "water-app";
  const byId = (id) => root.querySelector(`#${id}`);
  root.innerHTML = `
    <header class="masthead">
      <div class="wrap brand-row">
        <a class="brand" href="/" aria-label="Water monitor overview">
          <span class="brand-mark" aria-hidden="true"><svg viewBox="0 0 24 30"><path d="M12 2C9 7 3 13 3 19a9 9 0 0 0 18 0c0-6-6-12-9-17Z"/><path d="M7 19a5 5 0 0 0 5 5"/></svg></span>
          <span><span class="brand-title">Water monitor</span><span class="brand-sub" id="meter-id">Connecting to device</span></span>
        </a>
        <span class="connection" id="connection" role="status">Connecting…</span>
      </div>
      <nav class="wrap nav-row" aria-label="Main navigation">
        <a href="/" ${!graphsPage && !configPage && !networkPage && !exportPage ? 'aria-current="page"' : ""}>Overview</a>
        <a href="/water/graphs" ${graphsPage ? 'aria-current="page"' : ""}>Consumption</a>
        <a href="/water/config" ${configPage ? 'aria-current="page"' : ""}>Configuration</a>
        <a href="/water/network" ${networkPage ? 'aria-current="page"' : ""}>Network</a>
        <a href="/water/export" ${exportPage ? 'aria-current="page"' : ""}>Export</a>
      </nav>
    </header>
    <main class="wrap">
      <div class="page-heading">
        <div><p class="eyebrow">${exportPage ? "Backups" : networkPage ? "Connectivity" : configPage ? "Receiver setup" : graphsPage ? "Usage over time" : "Your water meter"}</p>
          <h1>${exportPage ? "Export & restore" : networkPage ? "Network settings" : configPage ? "Choose your water meter" : graphsPage ? "Consumption history" : "At a glance"}</h1>
          <p class="intro" id="subtitle">${exportPage ? "Download JSON backups and restore consumption history." : networkPage ? "Wi-Fi, device hostname and MQTT connection." : configPage ? "Scan nearby broadcasts, check the meter ID, then save your selection." : graphsPage ? "Hourly, daily and monthly usage, with coverage you can see." : "Current usage, reception and device health."}</p></div>
        <button class="refresh" id="refresh" type="button"><svg viewBox="0 0 18 18" aria-hidden="true"><path d="M14 6a6 6 0 1 0 1 5M14 2v4h-4"/></svg>Refresh</button>
      </div>
      <div class="notice" id="notice" role="status"></div>
      <section class="summary-grid" aria-label="Current consumption" ${configPage || networkPage || exportPage ? "hidden" : ""}>
        ${[["today", "Used today"], ["hour", "This hour"], ["total", "Total consumption"], ["month", "Previous month"]].map(([id, label], index) => `
          <article class="metric ${index === 0 ? "featured" : ""}"><h2 class="metric-label">${label}</h2>
            <p class="metric-value"><span id="${id}-value">—</span><span class="metric-unit" id="${id}-unit">${id === "total" ? "m³" : "L"}</span></p>
            <p class="metric-note" id="${id}-note">Waiting for readings</p></article>`).join("")}
      </section>
      <section id="overview" ${graphsPage || configPage || networkPage || exportPage ? "hidden" : ""}>
        <div class="section-grid">
          <article class="card"><div class="card-heading"><div><h2>Meter reception</h2><p class="card-subtitle">The latest decoded water-meter reading</p></div>
            <span class="pill" id="reading-pill">Waiting</span></div><dl class="facts" id="reception-facts"></dl></article>
          <article class="card"><div class="card-heading"><div><h2>Device information</h2><p class="card-subtitle">Receiver, network and clock</p></div></div><dl class="facts" id="device-facts"></dl></article>
        </div>
        <a class="section-link" href="/water/graphs"><div><strong>Explore consumption history</strong><span>24 hours, seven days and 12 months of usage</span></div><span class="arrow" aria-hidden="true">→</span></a>
        <a class="section-link" id="setup-link" href="/water/config" hidden><div><strong>Select a water meter</strong><span>Scan for broadcasts and choose the meter to monitor</span></div><span class="arrow" aria-hidden="true">→</span></a>
      </section>
      <section id="exports" ${!exportPage ? "hidden" : ""}>
        <div class="section-grid">
          <article class="card"><h2>Consumption data</h2><p class="card-subtitle">Meter identity, counting baselines, hourly, daily and monthly history.</p>
            <p class="field-help" id="backup-summary">Loading backup information…</p>
            <button type="button" id="download-consumption" class="primary" disabled>Export consumption JSON</button>
          </article>
          <article class="card"><h2>Configuration</h2><p class="card-subtitle">Wi-Fi, hostname, MQTT settings and selected meter.</p>
            <p class="field-help">Passwords are omitted. This file is a reference copy; configuration restore is not available.</p>
            <button type="button" id="download-configuration" class="primary" disabled>Export configuration JSON</button>
          </article>
        </div>
        <article class="card restore-card"><h2>Restore consumption</h2><p class="card-subtitle">Replace this receiver's consumption totals and graph history with a backup.</p>
          <p class="field-help">Use a consumption JSON export, up to 16 KiB. It must match the selected meter and timezone. An unconfigured receiver adopts the backup's meter. Network settings are kept.</p>
          <div class="field"><label for="restore-file">Consumption backup file</label><input type="file" id="restore-file" accept=".json,application/json"></div>
          <p class="field-help" id="restore-preview">Choose a backup to review before restoring.</p>
          <label class="switch-confirm"><input type="checkbox" id="restore-confirm" disabled> I understand this replaces the current consumption totals and graph history.</label>
          <div class="scan-actions"><button class="primary" type="button" id="restore-consumption" disabled>Restore consumption</button></div>
          <p class="action-message" id="backup-message" role="status"></p>
        </article>
      </section>
      <section id="network" ${!networkPage ? "hidden" : ""}>
        <article class="card network-state"><div><h2>Connection status</h2><p class="card-subtitle" id="network-status-text">Loading network settings…</p></div>
          <div class="network-pills"><span class="pill" id="wifi-connection">Wi-Fi</span><span class="pill" id="mqtt-connection">MQTT</span></div></article>
        <article class="card setup-hotspot" id="setup-hotspot" hidden><h2>Connected through the setup hotspot</h2>
          <p class="card-subtitle">Configure your normal Wi-Fi network below. This setup network has no internet connection.</p>
          <p class="field-help">Hotspot: <strong id="setup-hotspot-name"></strong> · Password: shown on the receiver's OLED.</p>
          <p class="field-help">Setup address: <a id="setup-hotspot-url"></a></p>
          <p class="field-help">The hotspot switches off after the receiver joins Wi-Fi. If a connection test fails, reconnect to this same hotspot after the rollback.</p></article>
        <div class="notice" id="network-reconnect" role="status"><p id="network-reconnect-text"></p><a id="network-reconnect-link">Open receiver after restart</a></div>
        <form id="network-form">
          <fieldset id="network-fields" disabled>
            <div class="section-grid">
              <article class="card"><div class="card-heading"><div><h2>Wi-Fi interface</h2><p class="card-subtitle">Station mode · automatic IP address (DHCP)</p></div></div>
                <div class="field"><label for="network-ssid">Network name (SSID)</label><input id="network-ssid" name="ssid" type="text" maxlength="32" required autocomplete="off"><p class="field-help">The exact network name, including spaces and capital letters.</p></div>
                <div class="field"><label for="network-hostname">Device hostname</label><div class="input-suffix"><input id="network-hostname" name="hostname" type="text" maxlength="31" pattern="[a-z0-9](?:[a-z0-9-]{0,29}[a-z0-9])?" required autocomplete="off" autocapitalize="none" spellcheck="false"><span>.local</span></div><p class="field-help">Up to 31 lowercase letters, numbers and hyphens. Changing this also changes the device's local address.</p></div>
                <div class="field"><label for="wifi-password-mode">Wi-Fi password</label><select id="wifi-password-mode"><option value="keep">Keep saved password</option><option value="replace">Set a new password</option><option value="clear">Open network (no password)</option></select><input id="network-wifi-password" type="password" maxlength="64" autocomplete="new-password" disabled aria-label="New Wi-Fi password"><p class="field-help" id="wifi-password-help">Saved passwords are never sent back to the browser.</p></div>
                <p class="field-help">Current IP address: <strong id="network-current-ip">—</strong></p>
              </article>
              <article class="card"><div class="card-heading"><div><h2>MQTT broker</h2><p class="card-subtitle">Plain MQTT over TCP</p></div></div>
                <fieldset class="mqtt-choice"><legend>MQTT connection</legend><label><input type="radio" name="mqtt_enabled" id="mqtt-enabled" value="true" checked> Enabled</label><label><input type="radio" name="mqtt_enabled" id="mqtt-disabled" value="false"> Disabled</label></fieldset>
                <p class="field-help">Disabling MQTT stops broker connections and publishing. Saved broker settings are kept.</p>
                <fieldset id="mqtt-fields">
                <div class="field-pair"><div class="field"><label for="network-mqtt-host">Broker address</label><input id="network-mqtt-host" type="text" maxlength="253" required autocomplete="off" autocapitalize="none" spellcheck="false"><p class="field-help">Hostname or IPv4 address, without a scheme or port.</p></div><div class="field port-field"><label for="network-mqtt-port">Port</label><input id="network-mqtt-port" type="number" min="1" max="65535" step="1" required></div></div>
                <div class="field"><label for="network-client-id">Client ID</label><input id="network-client-id" type="text" maxlength="64" autocomplete="off" spellcheck="false"><p class="field-help" id="client-id-help">Leave blank to generate a unique client ID.</p></div>
                <div class="field"><label for="network-mqtt-username">Username</label><input id="network-mqtt-username" type="text" maxlength="128" autocomplete="off" spellcheck="false"><p class="field-help">Leave blank if the broker does not require a username.</p></div>
                <div class="field"><label for="mqtt-password-mode">MQTT password</label><select id="mqtt-password-mode"><option value="keep">Keep saved password</option><option value="replace">Set a new password</option><option value="clear">Clear password</option></select><input id="network-mqtt-password" type="password" maxlength="256" autocomplete="new-password" disabled aria-label="New MQTT password"><p class="field-help" id="mqtt-password-help">Saved passwords are never sent back to the browser.</p></div>
                </fieldset>
                <p class="field-help">Changing the port does not enable TLS. The meter selection, consumption history and MQTT state topic are kept.</p>
              </article>
            </div>
          </fieldset>
          <div class="card network-save"><div><h2>Apply network settings</h2><p class="card-subtitle">Saving restarts the receiver. If the Wi-Fi connection fails within 90 seconds, the previous network settings are restored automatically.</p></div>
            <div class="scan-actions"><button class="primary" id="save-network" type="submit" disabled>Save &amp; restart</button><button class="secondary" id="reload-network" type="button">Reload saved settings</button></div>
            <p class="action-message" id="network-message" role="status"></p>
          </div>
        </form>
      </section>
      <section id="configuration" ${!configPage ? "hidden" : ""}>
        <div class="section-grid config-top">
          <article class="card"><div class="card-heading"><div><h2>Selected meter</h2><p class="card-subtitle">Saved on this receiver across restarts</p></div><span class="pill" id="selection-pill">Not configured</span></div>
            <p class="selected-id" id="selected-id">No meter selected</p><p class="muted" id="selected-description">Start a scan to choose a meter.</p>
          </article>
          <article class="card"><div class="card-heading"><div><h2>Find nearby meters</h2><p class="card-subtitle">Listen for broadcasts for 90 seconds</p></div></div>
            <p class="muted">The current meter keeps updating during a scan. Some meters broadcast less often; scan again if yours does not appear.</p>
            <div class="scan-actions"><button class="primary" id="start-scan" type="button">Start scan</button><button class="secondary" id="stop-scan" type="button" hidden>Stop scan</button><span class="muted" id="scan-progress" role="status">Ready to scan</span></div>
            <progress id="scan-timer" value="0" max="90" hidden aria-label="Meter scan progress"></progress>
          </article>
        </div>
        <p class="config-support">Receives <strong>T1</strong> broadcasts. This firmware decodes <strong>Diehl IZAR / SAP PRIOS</strong> water meters. Other detected meters are listed for identification but cannot be selected.</p>
        <p class="action-message" id="config-message" role="status"></p>
        <article class="card selection-review" id="selection-review" hidden>
          <h2 id="chosen-title">Review selection</h2><p class="muted" id="chosen-description"></p>
          <label class="switch-confirm" id="switch-confirm" hidden><input type="checkbox" id="confirm-switch">I understand that switching meters clears this receiver's previous consumption totals and graph history.</label>
          <div class="scan-actions"><button class="primary" type="button" id="save-meter">Save selection</button><button class="secondary" type="button" id="cancel-selection">Cancel</button><span class="muted" id="selection-help"></span></div>
        </article>
        <div class="results-heading"><h2>Detected meters</h2><span class="muted" id="meter-count">0 meters</span></div>
        <p class="notice" id="list-limit">The results list is full. Move closer to your meter and scan again if it is missing.</p>
        <div class="meter-results" id="meter-results"></div>
        <p class="card empty" id="scan-empty">Start a scan to discover nearby meter broadcasts.</p>
      </section>
      <section id="graphs" ${!graphsPage ? "hidden" : ""} aria-label="Consumption graphs">
        <div class="section-grid"><article class="card" id="hourly"></article><article class="card" id="daily"></article></div>
        <article class="card monthly-chart" id="monthly"></article>
        <div class="legend"><span><i class="swatch"></i>Recorded usage</span><span><i class="swatch amber"></i>Partial coverage</span>
          <span><i class="swatch grey"></i>No data</span><span>Dashed outline: current period</span></div>
        <p class="graph-note">Select a bar for details. Missing periods remain unknown. History is saved on the device.</p>
        <p class="graph-note">Period boundaries are approximate by one reception interval.</p>
      </section>
      <footer class="footer"><span id="updated" role="status">Loading device information…</span><span id="timezone">Calendar periods · Europe/London</span></footer>
    </main>`;
  document.body.prepend(root);

  function renderFacts(id, rows) {
    const facts = byId(id);
    if (!facts.children.length) {
      rows.forEach(() => {
        const row = document.createElement("div"); row.className = "fact";
        row.append(document.createElement("dt"), document.createElement("dd")); facts.append(row);
      });
    }
    rows.forEach(([label, value], index) => {
      facts.children[index].children[0].textContent = label;
      facts.children[index].children[1].textContent = value;
    });
  }

  function renderLive(data) {
    const model = overviewModel(data);
    byId("meter-id").textContent = data.live?.meter_id ? `Meter ${model.meterId}` : "No meter selected";
    byId("connection").textContent = model.status.label;
    byId("connection").className = `connection ${model.status.tone}`;
    byId("reading-pill").textContent = model.status.label;
    byId("reading-pill").className = `pill ${model.status.tone}`;
    model.metrics.forEach((metric) => {
      byId(`${metric.id}-value`).textContent = metric.value;
      byId(`${metric.id}-unit`).textContent = metric.unit;
      byId(`${metric.id}-note`).textContent = metric.note;
      byId(`${metric.id}-note`).className = `metric-note${metric.partial ? " partial-note" : ""}`;
    });
    renderFacts("reception-facts", model.reception);
    renderFacts("device-facts", model.device);
    byId("timezone").textContent = `Calendar periods · ${data.timezone || "Europe/London"}`;
    let notice = "";
    byId("setup-link").hidden = data.live?.status !== "unconfigured";
    if (data.live?.status === "unconfigured") notice = configPage || networkPage ? "" : "No meter selected. Open Configuration to scan and choose your water meter.";
    else if (data.live?.status === "stale") notice = "The meter has not been heard recently. Displayed readings may be out of date.";
    else if (data.live?.status === "waiting") notice = "Waiting for the first decoded meter reading since this restart.";
    if (!data.now) notice += `${notice ? " " : ""}Waiting for clock synchronisation; calendar totals may be unavailable.`;
    byId("notice").textContent = notice;
    byId("notice").className = `notice${notice ? " visible" : ""}`;
  }

  let currentBackup = null, restoreFileData = null, restoreBusy = false, restoreRequest = null, restoreSentAt = 0;
  function backupMessage(text, failed = false) {
    byId("backup-message").textContent = text;
    byId("backup-message").className = `action-message${failed ? " failed" : ""}`;
  }
  function restoreControls() {
    byId("restore-file").disabled = restoreBusy;
    byId("restore-confirm").disabled = !restoreFileData || restoreBusy;
    byId("restore-consumption").disabled = !currentBackup?.ready || !restoreFileData || !byId("restore-confirm").checked || restoreBusy;
  }
  function renderBackup(data) {
    currentBackup = data;
    byId("backup-summary").textContent = data.meter
      ? `Meter ${data.meter} · ${data.hours || 0} hourly, ${data.days || 0} daily and ${data.months || 0} monthly records. Last saved reading: ${data.last_reading_at ? new Date(data.last_reading_at * 1000).toLocaleString("en-GB") : "none yet"}.`
      : "Select a meter in Configuration before exporting consumption.";
    byId("download-consumption").disabled = !data.ready || !data.meter;
    byId("download-configuration").disabled = !data.ready;
    if (restoreRequest !== null && data.request_id === restoreRequest && data.result !== "pending") {
      const success = data.result === "applied";
      backupMessage(data.message || (success ? "Consumption restored." : "Restore failed."), !success);
      restoreBusy = false; restoreRequest = null;
      if (success) { restoreFileData = null; byId("restore-file").value = ""; byId("restore-confirm").checked = false; byId("restore-preview").textContent = "Choose another backup to review before restoring."; }
    } else if (restoreRequest !== null && Date.now() - restoreSentAt > 30000) {
      backupMessage("No restore confirmation received. Refresh to check receiver status before retrying.", true);
      restoreBusy = false; restoreRequest = null;
    }
    restoreControls();
  }
  async function downloadBackup(kind) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 10000);
    try {
      const response = await fetch(`/water/export-${kind}`, { cache: "no-store", signal: controller.signal });
      if (!response.ok) throw new Error("Could not download backup. Refresh and try again.");
      const data = await response.json();
      if (data.format !== `water-${kind}` || !(kind === "consumption" ? [1, 2] : [1]).includes(data.version)) throw new Error("Receiver returned an invalid backup.");
      const url = URL.createObjectURL(new Blob([JSON.stringify(data, null, 2) + "\n"], { type: "application/json" }));
      const link = document.createElement("a"); link.href = url;
      link.download = `water-${kind}-${new Date().toISOString().replace(/[:.]/g, "-")}.json`;
      document.body.append(link); link.click(); link.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
      backupMessage(`${kind === "consumption" ? "Consumption" : "Configuration"} JSON downloaded.`);
    } catch (error) { backupMessage(error.message, true); }
    finally { clearTimeout(timer); }
  }
  async function chooseRestoreFile() {
    const file = byId("restore-file").files[0];
    restoreFileData = null; byId("restore-confirm").checked = false; restoreControls();
    byId("restore-preview").textContent = "Choose a backup to review before restoring.";
    if (!file) return;
    try {
      if (file.size > 16384) throw new Error("Backup must be at most 16 KiB.");
      const data = JSON.parse(await file.text());
      if (byId("restore-file").files[0] !== file) return;
      const preview = backupPreview(data);
      if (currentBackup?.meter && preview.meter !== currentBackup.meter) throw new Error("Backup belongs to a different meter. Select the matching meter first.");
      restoreFileData = data;
      byId("restore-preview").textContent = `Meter ${preview.meter} · ${preview.hours} hourly, ${preview.days} daily and ${preview.months} monthly records · ${preview.epoch ? new Date(preview.epoch * 1000).toLocaleString("en-GB") : "no readings yet"}.`;
      backupMessage("Review the backup and confirm replacement below.");
    } catch (error) { backupMessage(error.message, true); }
    restoreControls();
  }
  async function restoreConsumption() {
    if (byId("restore-consumption").disabled) return;
    restoreBusy = true; restoreControls(); backupMessage("Sending backup for validation…");
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 10000);
    try {
      const response = await fetch("/water/restore-consumption", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(restoreFileData), signal: controller.signal });
      const result = await response.json();
      if (!response.ok || !Number.isInteger(result.request_id)) throw new Error(result.error || "Could not submit backup.");
      restoreRequest = result.request_id; restoreSentAt = Date.now();
      backupMessage("Backup accepted. Waiting for saved-data confirmation…");
      await refresh();
    } catch (error) { restoreBusy = false; backupMessage("Restore not confirmed. Refresh before retrying. " + error.message, true); }
    finally { clearTimeout(timer); restoreControls(); }
  }

  let currentNetwork = null;
  let networkLoadedRevision = null;
  let networkDirty = false;
  let networkBusy = false;
  let networkPendingRequest = null;
  let networkSubmittedRevision = null;
  let networkExpectRestart = false;
  const networkFields = {
    ssid: "network-ssid", hostname: "network-hostname", mqtt_host: "network-mqtt-host",
    mqtt_port: "network-mqtt-port", mqtt_client_id: "network-client-id", mqtt_username: "network-mqtt-username",
  };

  function networkMessage(text, failed = false) {
    byId("network-message").textContent = text;
    byId("network-message").className = `action-message${failed ? " failed" : ""}`;
  }

  function mqttControls() {
    byId("mqtt-fields").disabled = !byId("mqtt-enabled").checked;
    passwordControls();
  }

  function passwordControls() {
    for (const kind of ["wifi", "mqtt"]) {
      const replacing = byId(`${kind}-password-mode`).value === "replace";
      const input = byId(`network-${kind}-password`);
      input.disabled = !replacing;
      input.required = replacing;
      input.placeholder = replacing ? "Enter a new password" : "Saved password is not displayed";
      if (!replacing) input.value = "";
    }
  }

  function hydrateNetwork(model) {
    Object.entries(networkFields).forEach(([key, id]) => { byId(id).value = model.settings[key]; });
    byId("mqtt-enabled").checked = model.settings.mqtt_enabled;
    byId("mqtt-disabled").checked = !model.settings.mqtt_enabled;
    byId("wifi-password-mode").value = "keep";
    byId("mqtt-password-mode").value = "keep";
    byId("network-wifi-password").value = "";
    byId("network-mqtt-password").value = "";
    networkLoadedRevision = model.revision;
    networkDirty = false;
    mqttControls();
  }

  function renderNetwork(data) {
    currentNetwork = data;
    const model = networkModel(data);
    if (model.phase === "restarting") { networkExpectRestart = true; networkBusy = true; }
    if (networkPendingRequest !== null && data.request_id === networkPendingRequest && data.result !== "pending") {
      if (data.result === "applied") {
        networkExpectRestart = true;
        byId("network-wifi-password").value = "";
        byId("network-mqtt-password").value = "";
        networkMessage(data.action_message || "Settings saved. Receiver restarting.");
      } else {
        networkBusy = false;
        networkMessage(data.action_message || "Settings were not applied.", true);
      }
      networkPendingRequest = null;
    }
    const reconnected = networkExpectRestart && model.phase !== "restarting";
    const missedRestart = networkPendingRequest !== null && data.request_id === 0 &&
      networkSubmittedRevision !== null && model.revision > networkSubmittedRevision;
    if (reconnected || missedRestart) {
      networkExpectRestart = false; networkBusy = false; networkPendingRequest = null;
      networkDirty = false; networkLoadedRevision = null;
      networkMessage("Receiver reconnected. Check the connection status above.");
    }
    if (model.ready && (networkLoadedRevision === null || (!networkDirty && !networkBusy && model.revision !== networkLoadedRevision))) hydrateNetwork(model);
    byId("network-status-text").textContent = model.message || "Loading network settings…";
    byId("network-current-ip").textContent = model.ip || "Not connected";
    for (const [id, label, connected] of [["wifi-connection", "Wi-Fi", model.wifiConnected], ["mqtt-connection", "MQTT", model.mqttConnected]]) {
      byId(id).textContent = `${label}: ${label === "MQTT" && !model.settings.mqtt_enabled ? "disabled" : connected ? "connected" : "disconnected"}`;
      byId(id).className = label === "MQTT" && !model.settings.mqtt_enabled ? "pill" : `pill ${connected ? "good" : "warning"}`;
    }
    byId("wifi-password-help").textContent = model.settings.wifi_password_set
      ? "A Wi-Fi password is saved. Keep it, replace it, or explicitly choose an open network."
      : "No Wi-Fi password is saved. Choose a new password if the network requires one.";
    byId("mqtt-password-help").textContent = model.settings.mqtt_password_set
      ? "An MQTT password is saved. Keep it, replace it, or explicitly clear it."
      : "No MQTT password is saved.";
    byId("client-id-help").textContent = `Leave blank for a unique ID. Current: ${model.effectiveClientId || "waiting"}.`;
    byId("setup-hotspot").hidden = !model.setupActive;
    byId("setup-hotspot-name").textContent = model.setupSsid;
    byId("setup-hotspot-url").textContent = model.setupUrl;
    if (model.setupUrl) byId("setup-hotspot-url").href = model.setupUrl;
    const locked = networkBusy || !model.ready || ["restarting", "testing"].includes(model.phase);
    byId("network-fields").disabled = locked;
    byId("save-network").disabled = locked;
    byId("reload-network").disabled = networkBusy;
    passwordControls();
    const restarting = networkExpectRestart || model.phase === "restarting";
    byId("network-reconnect").className = `notice${restarting || model.phase === "testing" ? " visible" : ""}`;
    byId("network-reconnect-text").textContent = model.phase === "testing"
      ? "The receiver is testing Wi-Fi. A stable connection confirms the settings; failure restores the previous network automatically."
      : `The receiver is restarting. Connect your browser to ${model.reconnectSsid || "the configured Wi-Fi network"}, then open its new address. ${model.setupActive ? "If Wi-Fi fails, wait for rollback and reconnect to the same setup hotspot using the OLED password." : "If the connection fails, wait 90 seconds and return to the previous address."}`;
    byId("network-reconnect-link").hidden = !model.reconnectUrl;
    if (model.reconnectUrl) {
      byId("network-reconnect-link").href = model.reconnectUrl;
      byId("network-reconnect-link").textContent = model.reconnectUrl;
    }
  }

  async function saveNetwork(event) {
    event.preventDefault();
    if (byId("save-network").disabled || !byId("network-form").reportValidity()) return;
    const body = new URLSearchParams();
    Object.entries(networkFields).forEach(([key, id]) => body.set(key, byId(id).value));
    body.set("revision", String(networkLoadedRevision));
    body.set("mqtt_enabled", String(byId("mqtt-enabled").checked));
    for (const kind of ["wifi", "mqtt"]) {
      const mode = kind === "mqtt" && !byId("mqtt-enabled").checked ? "keep" : byId(`${kind}-password-mode`).value;
      body.set(`${kind}_password_mode`, mode);
      if (mode === "replace") body.set(`${kind}_password`, byId(`network-${kind}-password`).value);
    }
    networkBusy = true;
    networkSubmittedRevision = networkLoadedRevision;
    networkMessage("Sending settings to the receiver…");
    if (currentNetwork) renderNetwork(currentNetwork);
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 8000);
    try {
      const response = await fetch("/water/network-settings", { method: "POST", body, signal: controller.signal });
      const result = await response.json();
      if (!response.ok || !Number.isInteger(result.request_id)) throw new Error(result.error || "Could not submit network settings.");
      networkPendingRequest = result.request_id;
      networkMessage("Settings received. Waiting for validation before restarting…");
      await refresh();
    } catch (error) {
      networkBusy = false;
      networkMessage(error.name === "AbortError" ? "No confirmation received. Refresh to check whether the settings were applied." : error.message, true);
      if (currentNetwork) renderNetwork(currentNetwork);
    } finally { clearTimeout(timeout); }
  }

  let currentConfiguration = {};
  let chosenKey = null;
  let configBusy = false;
  let pendingRequestId = null;
  let pendingAction = "";
  let requestedAt = 0;
  const meterCards = new Map();

  function actionMessage(text, failed = false) {
    byId("config-message").textContent = text;
    byId("config-message").className = `action-message${failed ? " failed" : ""}`;
  }

  function renderConfiguration(data) {
    currentConfiguration = data;
    const model = configurationModel(data);
    if (pendingRequestId !== null && data.request_id === pendingRequestId && data.result !== "pending") {
      const success = data.result === "applied";
      actionMessage(data.message || (success ? "Action applied." : "Could not apply action."), !success);
      if (success && (pendingAction === "select_meter" || pendingAction === "start_scan")) {
        chosenKey = null;
        byId("confirm-switch").checked = false;
      }
      configBusy = false; pendingRequestId = null;
    } else if (pendingRequestId !== null && data.request_id > pendingRequestId) {
      actionMessage("Configuration was updated in another browser. The current selection is shown.");
      configBusy = false; pendingRequestId = null; chosenKey = null;
    } else if (pendingRequestId !== null && Date.now() - requestedAt > 15000) {
      actionMessage("Still waiting for device confirmation. Refresh before retrying.", true);
      configBusy = false; pendingRequestId = null;
    }
    byId("selected-id").textContent = model.selected ? model.selected.id : "No meter selected";
    byId("selected-description").textContent = model.selected
      ? `${model.selected.manufacturer} · Diehl IZAR / SAP PRIOS · ${model.selected.key}`
      : "Start a scan, compare the ID and reading with your physical meter, then save your selection.";
    byId("selection-pill").textContent = model.selected ? "Saved selection" : "Not configured";
    byId("selection-pill").className = `pill ${model.selected ? "good" : "warning"}`;
    byId("start-scan").disabled = configBusy || model.scanning;
    byId("start-scan").textContent = model.started ? "Scan again" : "Start scan";
    byId("stop-scan").hidden = !model.scanning;
    byId("stop-scan").disabled = configBusy;
    byId("scan-progress").textContent = model.scanning ? `Listening · ${model.remaining}s remaining` : model.started ? "Scan finished" : "Ready to scan";
    byId("scan-timer").hidden = !model.scanning;
    byId("scan-timer").value = 90 - Math.min(90, model.remaining);
    byId("meter-count").textContent = `${model.meters.length} ${model.meters.length === 1 ? "meter" : "meters"}`;
    byId("list-limit").className = `notice${data.list_full ? " visible" : ""}`;
    byId("scan-empty").hidden = model.meters.length > 0;
    byId("scan-empty").textContent = model.scanning ? "Listening for meter broadcasts…"
      : model.started ? "No meters were detected. Check the antenna and scan again. This receiver is listening in T1 mode."
      : "Start a scan to discover nearby meter broadcasts.";

    const keys = new Set(model.meters.map((meter) => meter.key));
    for (const [key, node] of meterCards) if (!keys.has(key)) { node.remove(); meterCards.delete(key); }
    model.meters.forEach((meter, index) => {
      let card = meterCards.get(meter.key);
      if (!card) {
        card = document.createElement("article"); card.className = "card meter-card";
        card.innerHTML = `<div class="card-heading"><div><h3 class="candidate-id"></h3><p class="card-subtitle candidate-manufacturer"></p></div><span class="pill candidate-support"></span></div>
          <dl class="facts"><div class="fact"><dt>Meter reading</dt><dd class="candidate-reading"></dd></div><div class="fact"><dt>Signal</dt><dd class="candidate-signal"></dd></div><div class="fact"><dt>Reception</dt><dd class="candidate-reception"></dd></div></dl>
          <p class="candidate-help muted"></p><button class="secondary choose-meter" type="button">Select meter</button>`;
        card.querySelector(".choose-meter").addEventListener("click", () => {
          chosenKey = meter.key; byId("confirm-switch").checked = false;
          actionMessage(""); renderConfiguration(currentConfiguration);
          byId("selection-review").scrollIntoView({ behavior: "smooth", block: "nearest" });
        });
        meterCards.set(meter.key, card);
      }
      const selected = model.selected?.key === meter.key;
      card.classList.toggle("chosen", chosenKey === meter.key);
      card.querySelector(".candidate-id").textContent = meter.id;
      card.querySelector(".candidate-manufacturer").textContent = `${meter.manufacturer} · ${meter.key}`;
      card.querySelector(".candidate-support").textContent = selected ? "Selected" : meter.supported ? "Decoded" : "Unsupported";
      card.querySelector(".candidate-support").className = `pill candidate-support ${meter.supported ? "good" : "warning"}`;
      card.querySelector(".candidate-reading").textContent = isNumber(meter.total_litres) ? `${formatValue(meter.total_litres / 1000, 3)} m³` : "Not decoded";
      card.querySelector(".candidate-signal").textContent = `${formatValue(meter.rssi_dbm)} dBm`;
      card.querySelector(".candidate-reception").textContent = `${formatValue(meter.frames)} frames · last seen ${formatValue(meter.age_s)}s ago`;
      card.querySelector(".candidate-help").textContent = !meter.supported ? "This firmware cannot decode this meter."
        : !meter.selectable ? "This result has expired. Scan again to select it." : "Compare this ID and reading with your physical meter.";
      const button = card.querySelector(".choose-meter");
      button.disabled = configBusy || selected || !meter.selectable;
      button.textContent = selected ? "Selected" : chosenKey === meter.key ? "Reviewing selection" : "Select meter";
      const list = byId("meter-results");
      if (list.children[index] !== card) list.insertBefore(card, list.children[index] || null);
    });
    const chosen = model.meters.find((meter) => meter.key === chosenKey);
    byId("selection-review").hidden = !chosen;
    if (chosen) {
      byId("chosen-title").textContent = `Select meter ${chosen.id}`;
      byId("chosen-description").textContent = `${chosen.manufacturer} · ${formatValue(chosen.total_litres / 1000, 3)} m³. Only this meter will update your readings and MQTT messages.`;
      const reset = selectionNeedsReset(model.selected, chosen.key);
      byId("switch-confirm").hidden = !reset;
      byId("confirm-switch").disabled = configBusy;
      byId("save-meter").disabled = configBusy || !chosen.selectable || (reset && !byId("confirm-switch").checked);
      byId("cancel-selection").disabled = configBusy;
      byId("selection-help").textContent = !chosen.selectable ? "Result expired. Scan again."
        : reset ? "A new usage history will start for this meter." : "Selection will be saved on this receiver.";
    }
  }

  async function sendConfiguration(action, key) {
    if (configBusy) return;
    configBusy = true;
    pendingAction = action;
    actionMessage("Sending action to the receiver…");
    renderConfiguration(currentConfiguration);
    const body = new URLSearchParams({ action });
    if (key) { body.set("key", key); body.set("current", currentConfiguration.selected?.key || "none"); }
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 8000);
    try {
      const response = await fetch("/water/configuration", { method: "POST", body, signal: controller.signal });
      const result = await response.json();
      if (!response.ok || !Number.isInteger(result.request_id)) throw new Error(result.error || "Could not submit action.");
      pendingRequestId = result.request_id; requestedAt = Date.now();
      actionMessage("Action received. Waiting for the device to apply it…");
      await refresh();
    } catch (error) {
      configBusy = false;
      actionMessage(error.name === "AbortError" ? "No confirmation received. Refresh to check whether the action was applied." : error.message, true);
      renderConfiguration(currentConfiguration);
    } finally { clearTimeout(timeout); }
  }

  const svgNS = "http://www.w3.org/2000/svg";
  const svgElement = (tag, attrs = {}, text = "") => {
    const node = document.createElementNS(svgNS, tag);
    Object.entries(attrs).forEach(([key, value]) => node.setAttribute(key, value));
    node.textContent = text;
    return node;
  };

  function renderChart(id, title, subtitle, points) {
    const article = byId(id);
    const expanded = article.querySelector("details")?.open || false;
    const scroll = article.querySelector(".plot")?.scrollLeft || 0;
    const focusedKey = article.contains(document.activeElement) ? document.activeElement?.getAttribute("data-key") : null;
    article.replaceChildren();
    const heading = document.createElement("h2"); heading.textContent = title;
    const sub = document.createElement("p"); sub.className = "card-subtitle"; sub.textContent = subtitle;
    const headingWrap = document.createElement("div"); headingWrap.className = "card-heading";
    const headingText = document.createElement("div"); headingText.append(heading, sub); headingWrap.append(headingText); article.append(headingWrap);
    if (!points.length) {
      const waiting = document.createElement("p"); waiting.className = "empty"; waiting.textContent = "Waiting for timestamped meter readings.";
      article.append(waiting); return;
    }
    const selected = points.find((point) => String(point.key) === article.dataset.selectedKey) || points[points.length - 1];
    const detail = document.createElement("p"); detail.className = "detail"; detail.setAttribute("aria-live", "polite");
    detail.textContent = description(selected);
    const plot = document.createElement("div"); plot.className = "plot";
    const svg = svgElement("svg", { viewBox: "0 0 620 235", role: "group", "aria-label": `${title}, litres` });
    const rawMax = Math.max(2, ...points.map((p) => p.value || 0));
    const power = 10 ** Math.floor(Math.log10(rawMax));
    const max = [1, 2, 5, 10].map((factor) => factor * power).find((value) => value >= rawMax);
    const left = 60, top = 18, height = 170, width = 545, step = width / points.length;
    [0, .5, 1].forEach((fraction) => {
      const y = top + height * (1 - fraction);
      svg.append(svgElement("line", { x1: left, x2: left + width, y1: y, y2: y, class: "axis" }));
      svg.append(svgElement("text", { x: left - 8, y: y + 4, "text-anchor": "end" }, (max * fraction).toLocaleString("en-GB")));
    });
    points.forEach((point, index) => {
      const x = left + index * step + 3;
      const barHeight = point.value === null ? height : Math.max(2, point.value / max * height);
      const group = svgElement("g", { tabindex: "0", role: "img", "aria-label": description(point), "data-key": point.key,
        class: `point${point.key === selected.key ? " selected" : ""}` });
      group.append(svgElement("title", {}, description(point)));
      group.append(svgElement("rect", {
        x, y: top + height - barHeight, width: Math.max(2, step - 6), height: barHeight, rx: 2,
        class: `${point.value === null ? "missing" : point.partial ? "partial" : "bar"}${point.current ? " current" : ""}`,
      }));
      ["pointerenter", "click", "focus"].forEach((event) => group.addEventListener(event, () => {
        detail.textContent = description(point); article.dataset.selectedKey = String(point.key);
        svg.querySelectorAll(".point").forEach((node) => node.classList.toggle("selected", node === group));
      }));
      svg.append(group);
      if (points.length <= 7 || index % 3 === 0 || index === points.length - 1) {
        svg.append(svgElement("text", { x: x + (step - 6) / 2, y: top + height + 23, "text-anchor": "middle" }, point.label));
      }
    });
    plot.append(svg); article.append(plot, detail); plot.scrollLeft = scroll;
    const disclosure = document.createElement("details"); disclosure.open = expanded;
    const summary = document.createElement("summary"); summary.textContent = "View data table"; disclosure.append(summary);
    const table = document.createElement("table");
    const head = table.createTHead().insertRow();
    ["Period", "Litres", "Coverage"].forEach((label) => { const th = document.createElement("th"); th.textContent = label; head.append(th); });
    const body = table.createTBody();
    points.forEach((point) => {
      const row = body.insertRow();
      [point.fullLabel, point.value === null ? "—" : point.value.toLocaleString("en-GB"),
        point.value === null ? "No data" : [point.current && "In progress", point.partial ? "Partial" : "Tracked"].filter(Boolean).join("; ")]
        .forEach((value) => { row.insertCell().textContent = value; });
    });
    const tableScroll = document.createElement("div"); tableScroll.className = "table-scroll"; tableScroll.append(table);
    disclosure.append(tableScroll); article.append(disclosure);
    if (focusedKey) article.querySelector(`[data-key="${focusedKey}"]`)?.focus({ preventScroll: true });
  }

  let pending = false;
  let lastChartSignature = "";
  let lastSuccessfulUpdate = "";
  let refreshTimer;
  function currentRefreshPolicy() {
    return refreshPolicy(exportPage ? "export" : configPage ? "configuration" : networkPage ? "network" : graphsPage ? "graphs" : "overview", {
      scanning: currentConfiguration.scanning === true,
      busy: exportPage ? restoreBusy : configPage ? configBusy : networkBusy || networkExpectRestart || networkPendingRequest !== null,
      phase: currentNetwork?.phase,
    });
  }
  function scheduleRefresh() {
    clearTimeout(refreshTimer);
    refreshTimer = setTimeout(() => {
      if (!document.hidden) refresh();
      else scheduleRefresh();
    }, currentRefreshPolicy().seconds * 1000);
  }
  function settingsHeader(subtitle, label, tone = "good") {
    byId("meter-id").textContent = subtitle;
    byId("connection").textContent = label;
    byId("connection").className = `connection ${tone}`;
    byId("notice").textContent = "";
    byId("notice").className = "notice";
  }
  async function refresh() {
    if (pending) return;
    pending = true;
    clearTimeout(refreshTimer);
    const button = byId("refresh"); button.disabled = true;
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 8000);
    try {
      const get = async (path) => {
        const response = await fetch(path, { cache: "no-store", signal: controller.signal });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        return response.json();
      };
      const data = await get(currentRefreshPolicy().path);
      if (data.schema !== 1) throw new Error("Unsupported response format");
      if (exportPage) {
        renderBackup(data); settingsHeader("JSON backups", "Receiver online");
        byId("timezone").textContent = "Export & restore";
      } else if (configPage) {
        renderConfiguration(data);
        const model = configurationModel(data);
        settingsHeader(model.selected ? `Meter ${model.selected.id}` : "No meter selected",
          model.scanning ? "Scanning" : "Receiver online");
        byId("timezone").textContent = "Meter configuration";
      } else if (networkPage) {
        renderNetwork(data);
        const model = networkModel(data);
        settingsHeader("Receiver settings", model.setupActive ? "Setup hotspot" : model.wifiConnected ? "Wi-Fi connected" : "Wi-Fi disconnected",
          model.wifiConnected ? "good" : "warning");
        byId("timezone").textContent = "Network configuration";
      } else renderLive(data);
      if (graphsPage) {
        const series = buildSeries(data);
        const signature = JSON.stringify([data.hours, data.days, data.months, series.hours.at(-1)?.key, series.days.at(-1)?.key, series.months.at(-1)?.key]);
        if (signature !== lastChartSignature) {
          renderChart("hourly", "Hourly consumption", "Last 24 hours · litres per hour", series.hours);
          renderChart("daily", "Daily consumption", "Last 7 days · litres per day", series.days);
          renderChart("monthly", "Monthly consumption", "Last 12 calendar months · litres per month", series.months);
          lastChartSignature = signature;
        }
      }
      lastSuccessfulUpdate = new Date().toLocaleTimeString("en-GB");
      byId("updated").textContent = `Updated ${lastSuccessfulUpdate} · refreshes every ${currentRefreshPolicy().seconds}s`;
    } catch (error) {
      const rebooting = networkPage && (networkExpectRestart || networkBusy);
      byId("connection").textContent = rebooting ? "Reconnecting" : "Device unreachable";
      byId("connection").className = `connection ${rebooting ? "warning" : "error"}`;
      byId("notice").textContent = rebooting ? "Waiting for the receiver to return. Use the reconnection address below; failed Wi-Fi changes revert after 90 seconds."
        : `Could not reach the device.${lastSuccessfulUpdate ? ` Displayed values were last refreshed at ${lastSuccessfulUpdate}.` : " Check the connection and try again."}`;
      byId("notice").className = "notice visible";
      byId("updated").textContent = lastSuccessfulUpdate ? `Last successful update ${lastSuccessfulUpdate}` : "Waiting for device connection";
    } finally {
      clearTimeout(timeout); pending = false; button.disabled = false; scheduleRefresh();
    }
  }
  byId("refresh").addEventListener("click", refresh);
  if (exportPage) {
    byId("download-consumption").addEventListener("click", () => downloadBackup("consumption"));
    byId("download-configuration").addEventListener("click", () => downloadBackup("configuration"));
    byId("restore-file").addEventListener("change", chooseRestoreFile);
    byId("restore-confirm").addEventListener("change", restoreControls);
    byId("restore-consumption").addEventListener("click", restoreConsumption);
  }
  if (networkPage) {
    byId("network-form").addEventListener("submit", saveNetwork);
    byId("network-form").addEventListener("input", () => { networkDirty = true; });
    for (const id of ["mqtt-enabled", "mqtt-disabled"]) byId(id).addEventListener("change", mqttControls);
    for (const kind of ["wifi", "mqtt"]) byId(`${kind}-password-mode`).addEventListener("change", () => {
      networkDirty = true; passwordControls();
    });
    byId("reload-network").addEventListener("click", () => {
      if (currentNetwork) { hydrateNetwork(networkModel(currentNetwork)); networkMessage("Saved settings reloaded."); }
    });
  }
  if (configPage) {
    byId("start-scan").addEventListener("click", () => sendConfiguration("start_scan"));
    byId("stop-scan").addEventListener("click", () => sendConfiguration("stop_scan"));
    byId("confirm-switch").addEventListener("change", () => renderConfiguration(currentConfiguration));
    byId("cancel-selection").addEventListener("click", () => { chosenKey = null; renderConfiguration(currentConfiguration); });
    byId("save-meter").addEventListener("click", () => {
      if (!byId("save-meter").disabled && chosenKey) sendConfiguration("select_meter", chosenKey);
    });
    renderConfiguration({});
  }
  renderFacts("reception-facts", overviewModel({}).reception);
  renderFacts("device-facts", overviewModel({}).device);
  if (graphsPage) {
    renderChart("hourly", "Hourly consumption", "Last 24 hours · litres per hour", []);
    renderChart("daily", "Daily consumption", "Last 7 days · litres per day", []);
    renderChart("monthly", "Monthly consumption", "Last 12 calendar months · litres per month", []);
  }
  refresh();
  document.addEventListener("visibilitychange", () => { if (!document.hidden) refresh(); });
})();
