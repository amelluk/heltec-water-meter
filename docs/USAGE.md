# Using the receiver

[Project overview](../README.md) · [Build guide](BUILD.md)

## Dashboard and OLED

The receiver serves its dashboard at `http://<hostname>/` or its DHCP IP address. The default mDNS hostname is `esphome-wmbus-heltec-v4.local`. JavaScript and CSS are embedded in the firmware; no CDN or cloud dashboard is required.

| Tab | What it shows or changes |
| --- | --- |
| Overview | Today's and this hour's usage, cumulative reading, previous-month usage, reception and device information |
| Consumption | Last 24 hours, seven days and 12 calendar months of usage, selectable bars and accessible data tables |
| Configuration | A 90-second meter scan and persistent selection of a supported, recently decoded meter |
| Network | Wi-Fi SSID/password, hostname and MQTT enabled state, broker, port, client ID and credentials |
| Export | Separate consumption/configuration JSON downloads, and consumption restore |

The OLED alternates consumption and reception details. An asterisk marks a partial period. During Wi-Fi recovery it shows the setup SSID, password and address instead.

## Meter selection and consumption

Start a scan in Configuration, then compare the meter ID and reading with your physical meter. Only supported Diehl IZAR / SAP PRIOS broadcasts that were decoded recently can be selected. Other detected IDs are informational. This firmware listens in T1 mode; it is not a universal decoder for all wireless M-Bus meters.

Selecting a **different** meter starts new counters and history; export first if you want to retain the old meter's data. Selecting the same meter again keeps its history.

Consumption is derived from integer changes in the cumulative meter reading. Days use the configured timezone; hours use actual UTC-hour boundaries, so the repeated hour at the end of daylight saving remains two distinct hours. The first observed period and periods spanning reception gaps may be partial. Missing data is not zero consumption. Totals belong to calendar periods, not rolling 24-hour or 60-minute windows.

The browser displays 24 hourly, seven daily and 12 monthly periods, including the current month. The receiver retains 48 hourly, 14 daily and 12 monthly buckets. Monthly totals follow the configured local calendar. This is bounded device history, not indefinite storage. Export backups or record MQTT/Home Assistant data elsewhere for long-term retention.

## Network setup and recovery

On first boot, a `WaterMeter-XXXXXX` hotspot starts immediately because no Wi-Fi network has been saved. If a previously configured Wi-Fi connection fails, it appears after about 30 seconds. Each receiver generates a password, stores it independently of the normal Wi-Fi profile and displays it on the OLED. Connect to that network and open `http://192.168.4.1/` if the setup page does not appear automatically.

The hotspot has no internet connection. It closes when the receiver joins Wi-Fi. The Network page saves a proposed configuration and restarts the receiver; it commits after a stable Wi-Fi connection, or rolls back after a failed 90-second trial. An interrupted trial also rolls back. Reconnect to the previous Wi-Fi/address or the same hotspot after rollback. MQTT connectivity does not determine whether Wi-Fi settings pass their trial.

No `secrets.yaml` or compiled-in Wi-Fi/MQTT credentials are needed. Enter them on the Network page; they are stored on the receiver and retained across normal OTA updates. Fresh receivers start with MQTT disabled.

The dashboard is HTTP and MQTT is plain TCP. Configure access on a trusted local network. Changing MQTT's port does not enable TLS. The supplied YAML does not configure dashboard authentication, API encryption or an OTA password; review those settings for your deployment.

## MQTT and Home Assistant

MQTT is optional. Select **Enabled** or **Disabled** in Network and apply using **Save & restart**. Disabling it keeps broker credentials for later use and stops broker connections and publishing.

The default state topic is `watermeter/water/state`. Messages are published when monitored values change, after a reconnect or freshness transition, and on a five-minute heartbeat. Reading freshness expires after two minutes without a decoded frame by default. Raw telegram/diagnostic topics and automatic entity state publishing are suppressed. Discovery is disabled; Home Assistant's native ESPHome API remains available independently.

The MQTT JSON includes meter identity, boot/sequence information, status, cumulative and previous-month readings, battery estimate, RSSI and timestamps. Daily and hourly counters are shown on the OLED/dashboard and included in the consumption export; the current MQTT payload does not include those counters.

## Backups and restore

### Export consumption

Choose **Export consumption JSON**. The file includes the selected meter identity, timezone, counting baselines and retained hourly/daily/monthly history. It contains the state needed to resume counting after a restore, not just the visible graph points. Downloads use a timestamped filename.

### Export configuration

Choose **Export configuration JSON**. The file records Wi-Fi SSID, hostname, MQTT enabled state, broker settings, client ID, username, selected meter, timezone and radio mode. Password-presence flags are included, but **Wi-Fi/MQTT password values are omitted**. Keep those credentials separately. Configuration restore is not implemented; this export is a reference copy for manual reconfiguration.

### Restore consumption

1. Open Export and choose a consumption JSON file, no larger than **16 KiB**.
2. Review the meter, record counts and reading timestamp in the preview.
3. Confirm that restoring replaces the receiver's current consumption totals and graph history.
4. Select **Restore consumption**, then wait for the saved-data confirmation.

The receiver validates the format/version, timezone, numeric ranges, dates, history slots and consistency of counters. Version 2 consumption backups include monthly history. Older version 1 files remain importable; their retained daily records seed partial monthly totals. If a meter is already selected, it must match the backup. An unconfigured receiver adopts the backup's meter. Non-empty backups require a synchronised clock and cannot be dated in the future. Wait for pending network changes to finish first.

Restore replaces the consumption profile; it does not merge two histories or restore network credentials. Validated data is saved to flash before success is reported. If saving fails, the previous profile is reinstated and an error is returned. Live radio details wait for the next meter broadcast. The next cumulative total continues from the saved baseline; usage crossing a long unobserved period boundary remains partial.

## Firmware updates and persistence

Normal OTA updates preserve the meter/profile and network preferences. The first update adding monthly history migrates the old hourly/daily profile without clearing it. Available daily records seed partial monthly totals; months without recorded data remain unknown. Consumption is explicitly saved before OTA starts and during orderly shutdown. Routine writes are batched at five-minute intervals to limit flash wear, so sudden power loss can lose the latest unsaved snapshot. Within the same period, a later cumulative reading can recover usage since the saved baseline.

Export before updating. Full flash erasure, changed storage keys/layouts without migration, or switching meters can remove current device history. Previously lost history cannot be reconstructed from the current cumulative total alone. Preserve the original JSON backups; a configuration export is not a substitute for a consumption backup.
