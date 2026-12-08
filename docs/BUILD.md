# Build and flash from scratch

[Project overview](../README.md) · [Using the receiver](USAGE.md)

This guide builds `heltec-water.yaml` from source and installs it on a Heltec WiFi LoRa 32 V4. The documented builder is **ESPHome 2026.11.2**. A successful compilation verifies the firmware artifact; radio reception, OLED operation and network recovery still need checking on your own receiver.

## 1. Prepare the hardware and tools

You need:

- A **Heltec WiFi LoRa 32 V4** with ESP32-S3, SX1262, 16 MB flash and the built-in 128 × 64 OLED. Match the board and antenna's RF band to your meter. Do not substitute a V3 or V4 R8 pin/memory configuration without checking it.
- A suitable antenna, a stable USB power supply and a **USB data cable**.
- A compatible Diehl IZAR / SAP PRIOS meter broadcasting wireless M-Bus T1 frames. The Configuration page will identify unsupported broadcasts, but cannot make them decodable.
- A computer with **Python 3.13** and Git installed. ESPHome 2026.11.2 accepts Python 3.12–3.15; the commands below use 3.13.
- Internet access for Python packages, the ESP-IDF toolchain, the external radio component and the Roboto font used by the OLED.
- A 2.4 GHz Wi-Fi network. An MQTT broker and Home Assistant are optional.

See the official [ESPHome installation guide](https://esphome.io/install/) for platform prerequisites and [Heltec's board documentation](https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/) for board identification and USB/boot details.

## 2. Get the source

On the repository's GitHub page, select **Code → Download ZIP**, extract it, and open a terminal in the extracted directory containing `heltec-water.yaml`.

Alternatively, copy this repository's HTTPS clone URL from GitHub and run:

```sh
git clone YOUR_COPIED_REPOSITORY_URL heltec-water
cd heltec-water
```

Replace `YOUR_COPIED_REPOSITORY_URL` with the actual URL.

The build needs these project files:

```text
heltec-water.yaml
requirements-build.txt
izar_decoder.h
water_*.h
components/water_setup/__init__.py
web/consumption-graphs.js
web/dashboard.css
```

Keep that directory structure. In particular, `components/water_setup` enables captive DNS for the shared offline setup interface; the web assets must be embedded during compilation.

The firmware downloads its `wmbus_radio` component through the `external_components` declaration in the YAML. There are no source submodules or bundled Python environments to initialise. Create a local `.venv` as below. Generated files and downloaded components live under the ignored `.esphome/` directory.

## 3. Create a clean Python environment

### macOS or Linux

```sh
python3.13 --version
python3.13 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade pip
python -m pip install -r requirements-build.txt
esphome version
```

The final command should report `2026.11.2`. Use this environment whenever you build or upload; in a new terminal, run `source .venv/bin/activate` again.

### Windows PowerShell

```powershell
py -3.13 -m venv .venv
.\.venv\Scripts\python.exe -m pip install --upgrade pip
.\.venv\Scripts\python.exe -m pip install -r requirements-build.txt
.\.venv\Scripts\python.exe -m esphome version
```

For the remaining ESPHome commands on Windows, replace `esphome` with `.\.venv\Scripts\python.exe -m esphome`. This works without activating a PowerShell script.

`requirements-build.txt` pins ESPHome. The external radio component currently follows upstream `main`, so this is not a complete dependency lock. For a reproducible release, record and pin the tested upstream commit in the YAML's `github://...@REF` source instead of assuming `main` is unchanged.

## Configure credentials in the browser

No `secrets.yaml` is needed to build this firmware. A fresh receiver starts with no Wi-Fi station credentials and MQTT disabled. Its password-protected setup hotspot starts immediately after boot; the OLED shows its SSID and generated password.

After flashing, connect to `WaterMeter-XXXXXX`, open `http://192.168.4.1/`, and enter Wi-Fi and optional MQTT settings on the Network page. Credentials are stored on the receiver, not compiled into the firmware. Existing saved settings survive normal OTA updates.

## 4. Review the firmware settings

The substitutions at the top of `heltec-water.yaml` contain the device name, MQTT state topic, freshness threshold, heartbeat and consumption timezone. Defaults include:

| Setting | Default |
| --- | --- |
| Device hostname | `esphome-wmbus-heltec-v4` |
| MQTT on a fresh receiver | Disabled |
| MQTT state topic | `watermeter/water/state` |
| Stale reading threshold | 120 seconds |
| MQTT heartbeat | 300 seconds |
| Consumption timezone | `Europe/London` |
| Dashboard | HTTP, port 80 |
| Setup hotspot | `WaterMeter-XXXXXX`, `192.168.4.1` |

Choose the consumption timezone before collecting history. Restore requires a matching timezone. Meter selection is made in the browser after installation; there is no meter ID to edit in the YAML.

The supplied V4 hardware mapping is:

| Interface | GPIO / setting |
| --- | --- |
| OLED SDA / SCL / reset | 17 / 18 / 21; I²C address `0x3C` |
| Peripheral power | GPIO36, inverted |
| SPI clock / MOSI / MISO | 9 / 10 / 11 |
| SX1262 CS / reset / busy / IRQ | 8 / 12 / 13 / 14 |
| RF front end enable / control / PA | 2 / 7 / 46 |
| Radio reference and switch | TCXO enabled, DIO2 RF switch enabled |
| Memory | 16 MB flash, quad PSRAM |

## 5. Validate and compile

```sh
esphome config heltec-water.yaml
esphome compile heltec-water.yaml
```

The first build downloads dependencies and takes longer than later builds. Look for `Successfully compiled program` and check any warnings before uploading. The configuration contains no Wi-Fi or MQTT credentials.

Generated artifacts are under:

```text
.esphome/build/esphome-wmbus-heltec-v4/build/firmware.factory.bin
.esphome/build/esphome-wmbus-heltec-v4/build/firmware.ota.bin
.esphome/build/esphome-wmbus-heltec-v4/build/firmware.elf
```

The directory name follows `devicename` if you change it. Prefer the ESPHome upload command below; it selects the appropriate upload method and image. `firmware.factory.bin` is a factory/serial image; `firmware.ota.bin` is for OTA installation, not a whole-flash image.

## 6. Flash over USB for the first installation

Connect the receiver using a USB data cable, then run:

```sh
esphome upload heltec-water.yaml
```

Choose the connected USB serial device when prompted. If it is not detected, check the cable and your operating system's serial-device permissions. If automatic bootloader entry fails, hold the board's **BOOT** button while pressing and releasing **RESET**, then release BOOT and retry the upload, following Heltec's instructions for your board revision.

For logs:

```sh
esphome logs heltec-water.yaml
```

You can also use `esphome run heltec-water.yaml` to compile, upload and open logs in one command.

## 7. Configure the receiver

1. On first boot, connect to the `WaterMeter-XXXXXX` hotspot using the password shown on the OLED. It starts immediately when no Wi-Fi network is saved. Open `http://192.168.4.1/` if the setup page does not appear automatically. The hotspot has no internet connection; keep your phone/computer connected while configuring the receiver.
2. In **Network**, enter Wi-Fi and hostname settings, enable or disable MQTT, and select **Save & restart**. MQTT starts disabled; if you enable it, enter the broker address, port and credentials. A failed Wi-Fi trial rolls back after 90 seconds; reconnect using the previous network or the same setup hotspot. A broker outage alone does not trigger a Wi-Fi rollback.
3. Join your normal Wi-Fi network and open `http://esphome-wmbus-heltec-v4.local/` or your chosen hostname. If mDNS does not work, use the DHCP IP shown in your router. After a previously configured Wi-Fi connection fails, the recovery hotspot appears after about 30 seconds.
4. In **Configuration**, start a 90-second scan. Compare the meter ID and cumulative reading with your physical water meter, then select the correct supported meter.
5. Wait for clock synchronisation and further meter broadcasts. Confirm that totals, signal strength and reception age update. Complete hourly/daily totals need observations across the relevant calendar period; the first period is normally partial.

See [Using the receiver](USAGE.md) for backup, restore and MQTT behaviour.

## Updating existing receivers

Before updating, download a consumption backup from **Export**. Then activate your Python environment and run:

```sh
esphome compile heltec-water.yaml
esphome upload heltec-water.yaml --device esphome-wmbus-heltec-v4.local
```

Use the saved hostname or IP if you changed it in Network. The firmware saves consumption before OTA and during orderly shutdown. Normal OTA updates retain NVS preferences, including the selected meter, consumption/history and network profiles. Full flash erasure or an incompatible storage-layout change can remove that data; a JSON backup provides a separate recovery path. Unexpected power loss can lose changes since the last five-minute flash checkpoint.

After uploading, refresh the browser to load the embedded dashboard assets. Wait for clock sync before deciding that period totals are missing. Restored totals for the current period can appear before the next meter broadcast, labelled as saved values.

Use **Export → Restore consumption** if needed. Configuration exports are reference copies and cannot be restored through that control. The active consumption profile uses `meter_profile_v2`; `meter_profile_v1` is retained for migration from older firmware. Never rename either persistent key or change its binary layout without a migration. Header size checks guard both formats.

## Optional developer checks

Node.js is only needed for dashboard tests and the local preview, not to build the firmware:

```sh
node tests/consumption_graphs_test.cjs
node tests/dashboard_preview.cjs --screenshots
```

Open `http://127.0.0.1:8765/`. This is a **sample-data fixture**: it does not receive radio packets, configure a real receiver or validate physical flash/network operation. Stop it with Ctrl+C.

To run the native C++ checks after a firmware build, use a C++17 compiler. The backup test uses the ArduinoJson headers downloaded by ESPHome. On macOS with Clang:

```sh
mkdir -p /tmp/heltec-water-tests
(
for test in tests/*_test.cpp; do
  binary="/tmp/heltec-water-tests/$(basename "$test" .cpp)"
  clang++ -std=c++17 -fsanitize=address,undefined \
    -I .esphome/build/esphome-wmbus-heltec-v4/managed_components/bblanchon__arduinojson/src \
    "$test" -o "$binary" || exit 1
  "$binary" || exit 1
done
)
```

Adjust the build-directory name if you changed `devicename`. On Linux, `g++` with the corresponding sanitizer packages can be used. Tests cover consumption periods, history, meter configuration, network trials, setup credentials and JSON backup validation. They complement on-device acceptance checks.

The ESP32 target has smaller stacks than a host test process. After compiling,
check the actual project stack frames in the unstripped firmware ELF:

```sh
python tests/check_firmware_stacks.py .esphome/build/esphome-wmbus-heltec-v4/build/firmware.elf
```

The checker finds the Xtensa toolchain in common ESPHome cache locations; use
`--objdump /path/to/xtensa-esp32s3-elf-objdump` if necessary. It rejects project
handlers and generated YAML lambdas with entry frames larger than 1024 bytes.
This is a regression check, not a measurement of total task-stack headroom.
Consumption restore parsing runs on the main task with its large workspace on
the heap; the HTTP task only queues the bounded upload.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Wrong Python version or ESPHome cannot install | Create `.venv` with Python 3.13 and activate it before installing requirements. |
| Build cannot download a component or font | Check internet access to GitHub, package/toolchain hosts and Google Fonts. The device UI itself needs no hosted assets. |
| `.local` address does not resolve | Use the DHCP IP address, or the hostname saved on the Network page. |
| Need to change Wi-Fi or MQTT credentials | Use the Network page; credentials are not part of the build configuration. |
| Scan finds a meter but selection is unavailable | Check the supported decoder, T1 mode and candidate freshness; scan again if the result expired. |
| Daily/hourly figures are blank | Wait for clock sync and a reading in the current period. Missing observations are not treated as zero. |
| Restore is rejected | Use the consumption export, correct meter and timezone, a valid clock and a file no larger than 16 KiB. |

For a clean generated build, `esphome clean heltec-water.yaml` removes build artifacts on the computer. It does not erase receiver flash. Recompile afterwards.
