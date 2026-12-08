# Heltec Water Monitor

**Your water usage, on the receiver and in your browser.**

Turn a Heltec WiFi LoRa 32 V4 into a local wireless water-meter monitor. Read a compatible meter over wireless M-Bus, see today's and this hour's consumption on the OLED, and explore usage in a web dashboard hosted by the receiver itself.

No cloud account is needed. MQTT and Home Assistant integration are optional.

**[Build and flash your receiver](docs/BUILD.md)** · [Using the dashboard](docs/USAGE.md) · [Check compatibility](#compatibility)

![Overview dashboard showing daily and hourly consumption, meter reception and device information](docs/screenshots/overview.png)

*Screenshots show the actual dashboard running locally with synthetic sample data, not readings from a real meter.*

## Why build it?

- **See water use at a glance.** Cumulative reading, daily and hourly consumption, previous-month usage and meter battery estimate.
- **Explore consumption.** Interactive hourly, daily and monthly graphs, with missing data and partial periods clearly marked.
- **Choose your meter in the browser.** Scan nearby broadcasts, compare IDs and readings, then save the correct meter. No personal meter ID is hard-coded.
- **Keep everything local.** The dashboard's scripts and styles are served from the device and work without internet access. Calendar totals need a synchronised clock.
- **Connect it your way.** Configure Wi-Fi, hostname and MQTT from the Network tab; enable or disable MQTT with radio buttons.
- **Recover Wi-Fi access.** A password-protected setup hotspot appears when the receiver cannot connect. Its credentials are shown on the OLED.
- **Take your history with you.** Download separate consumption and configuration JSON files, and restore consumption from a validated backup.

## See your consumption

The Consumption tab shows the last 24 hours, seven days and 12 calendar months. Select a bar for details or open the data table. The receiver retains up to 48 hourly, 14 daily and 12 monthly records for export.

![Hourly, daily and monthly consumption graphs with coverage indicators](docs/screenshots/consumption.png)

Usage is calculated from changes in the meter's cumulative total. A partial period is labelled instead of pretending that missing readings mean zero use. Period boundaries are approximate by one reception interval.

## Find your meter. Keep a backup.

The Configuration tab listens for broadcasts for 90 seconds and shows meter IDs, readings and signal strength. Supported, recently decoded meters can be selected; other detected meters are listed for identification.

![Meter discovery showing supported meters, a selected meter and an unsupported candidate](docs/screenshots/configuration.png)

The Export tab downloads counting baselines and graph history in a restorable consumption file. A separate configuration export records network settings and the selected meter; **passwords are omitted**. Consumption restore checks the file, meter identity, timezone and history before replacing data and saving it to flash.

![Export tab with matching JSON download buttons and a consumption restore option](docs/screenshots/export.png)

## Compatibility

| Part | Current support |
| --- | --- |
| Receiver | Heltec **WiFi LoRa 32 V4**, ESP32-S3, SX1262, 16 MB flash and built-in 128 × 64 OLED |
| Radio mode | Wireless M-Bus **T1**; the SX1262 is used for wireless M-Bus reception, not LoRaWAN |
| Meter decoding | **Diehl IZAR / SAP PRIOS**, as implemented in this repository's decoder |
| Networking | 2.4 GHz Wi-Fi, DHCP, device-hosted HTTP dashboard, optional plain MQTT over TCP |
| Calendar periods | `Europe/London` by default, configurable in the YAML before building |
| Verified builder | ESPHome **2026.11.2** |

This is not a universal wireless M-Bus decoder. Receiving a broadcast does not guarantee that its payload can be decoded or selected. Other Heltec board revisions and radio variants need their own verified pin and hardware configuration.

## Get started

1. Download this repository using **Code → Download ZIP**, or clone it using the URL shown by GitHub.
2. Follow **[Build and flash from scratch](docs/BUILD.md)**. It includes the Python environment, build commands and first USB flash. No `secrets.yaml` is required.
3. On first boot, connect to the setup hotspot using the OLED credentials, open `http://192.168.4.1/`, and configure Wi-Fi in Network. Then open `http://esphome-wmbus-heltec-v4.local/` or the IP address assigned by your router.
4. In **Configuration**, scan for your meter and compare its ID and cumulative reading with the physical meter before selecting it.
5. Use **Export** to keep a consumption backup before future updates.

The `WaterMeter-XXXXXX` hotspot starts immediately on a fresh receiver, or after about 30 seconds when a saved Wi-Fi connection fails. Its password appears on the OLED. MQTT is disabled until you enable and configure it in Network.

## Documentation

- **[Build guide](docs/BUILD.md)** — dependencies, first flash, OTA updates, tests and troubleshooting.
- **[Using the receiver](docs/USAGE.md)** — dashboard tabs, Wi-Fi recovery, MQTT, persistence and backups.
- **[Screenshot notes](docs/screenshots/README.md)** — how the documentation images were captured using sample data.
- **[Third-party notices](licenses/README.md)** — attribution and license text for the adapted meter decoder.

The firmware uses [ESPHome](https://esphome.io/) and the upstream [wireless M-Bus radio component](https://github.com/Kustonium/esphome-wmbus-bridge-rawonly). Hardware information is available in the [Heltec LoRa32 documentation](https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/).
