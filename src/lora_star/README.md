# PowerEye ESP32 hub and mobile website

The LoRa hub serves the mobile-first PowerEye interface directly at
`http://192.168.4.1`. The interface uses only readings received and analyzed by
the ESP32 firmware: it has no simulated or placeholder telemetry.

The LoRa firmware has been build-checked, but still needs validation with the
actual boards, sensors, and radio links.

## What the website does

- **Home / Power Map:** shows only nodes registered on the hub, with their
  actual voltage, current, power, sensor status, last-heard age, and link
  quality. Unregistered nodes never appear as map devices.
- **Add Device:** lists real nodes discovered by the hub. Register a discovered
  node, optionally name it, rename it later, or remove it from the map. The
  registry and names are saved in hub flash and are shared by every phone
  connected to that hub.
- **History:** charts actual samples held by the hub for a selectable time
  range and metric, and downloads the hub's CSV.
- **Live events:** records sensor-status changes and node offline/online
  transitions detected while that page is open. The browser Notifications API
  is offered where supported and permitted; the in-page event list works
  regardless of notification permission.

“Remove” unregisters a node from the map; it does not erase its measurements
from history or stop the radio node. A removed node that is still transmitting
will appear under Discovered nodes and can be registered again.

The map is a list of independent LoRa nodes, not an electrical wiring diagram.
The firmware has no source/load or parent-circuit metadata.

## Current firmware settings

These are the current values in `config.h` (which must be identical on the hub
and every node):

| Setting | Current value |
|---|---:|
| Node IDs | 1–8 |
| Hub poll cycle | 1 second |
| Node sample interval | 1 second |
| Samples held on each node | 1,200 (about 20 minutes) |
| Hub history with PSRAM | 8 hours |
| Hub history without PSRAM | 5 minutes |
| LoRa | 915 MHz, SF7, 500 kHz bandwidth, 10 dBm |

Hub history is in RAM/PSRAM and is cleared by a hub reboot. Node buffers are
also volatile and are cleared when their node reboots. Export important data
regularly.

## Build and upload

Install PlatformIO Core (or the VS Code PlatformIO extension), the Espressif
ESP32 platform, and the dependencies declared by `platformio.ini`. Connect a
Seeed XIAO ESP32-S3 with a Wio-SX1262 radio and its LoRa antenna attached.

From the repository root:

```powershell
pio run -e lora_star
pio device list
pio run -e lora_star -t upload --upload-port COMx
pio device monitor --port COMx --baud 115200
```

Replace `COMx` with the port shown by `pio device list`. To use the default
upload port, omit `--upload-port COMx`. Enable OPI PSRAM in the board settings
for the hub if you want its full eight-hour history. If upload does not start,
put the XIAO into bootloader mode with its BOOT button and retry.

Flash the same firmware and `config.h` to the hub and all nodes. Configure each
board in the Serial Monitor at 115200 baud with line ending set to Newline.
Settings survive reboot:

```text
role hub
```

Use the above on the board intended as the hub. It reboots into hub mode. On
each node board, configure a unique ID from 1 to 8:

```text
role node
id 1
```

`role node` reboots; enter `id 1` afterwards if needed. Repeat with `id 2`,
`id 3`, etc. for other nodes. `show` confirms the saved role and ID. Never
transmit without the LoRa antenna attached.

## Start with an empty map, then add nodes

1. **Start with the hub only.** Power on the configured hub. Wait for its
   Serial Monitor to report the Wi-Fi access point and `HUB running`.
2. **Connect a phone to the hub Wi-Fi.** Join `LoRa-Hub` (default password
   `lorahub123`; both are configurable in `config.h`). Accept the “no internet”
   prompt and stay connected to that network.
3. **Open the website.** Visit `http://192.168.4.1`. The first page load sets
   the hub's clock from the phone. The Power Map starts empty on a new hub.
   If this hub has previously registered devices, open **Add Device** and
   choose **Remove** for each one to return to an empty map. This does not
   erase hub history.
4. **Configure and power on one node.** Make sure it has the same firmware and
   `config.h`, is set to `role node`, and has a unique ID (for example `id 1`).
   Wait several seconds for the hub's automatic discovery probes to reach it.
5. **Register it in the website.** Open **Add Device**. When the actual node
   appears under **Discovered nodes**, optionally enter a display name and tap
   **Add to map**. It then appears on the Power Map. Its name and registration
   are saved on the hub and appear on other connected phones too.
6. **Repeat for each node.** Configure each node with its own unused ID, power
   it on, wait for it to be discovered, then register it. The hub currently
   supports IDs 1–8.

If a node does not appear, verify its ID with `show`, confirm its firmware
configuration matches the hub, check that its antenna is attached, and wait
for the discovery cycle. A node is not added merely because its ID was typed
into the website: it must have replied to the ESP32 hub first.

The hub discovers unknown IDs automatically; the website does not issue a
radio pairing command. A node removed from the map remains an active radio
node and may be registered again later.

## Multiple phones and notifications

Any number of phones within Wi-Fi range can open the same hub page. Every page
reads the same live values and hub-side registered-device list. The Add/Remove
and naming changes are shared because they are stored by the hub, not in
individual browser storage.

Tap **Enable phone alerts** while the website is open to request browser
notification permission. If the browser/operating system supports web
notifications on this local HTTP page and permission is granted, status
transitions can create phone notifications. The live in-page event list does
not require permission. Notifications are best-effort and are not an electrical
safety alarm.

## History and CSV

The History page charts hub-held samples by power, voltage, current, or
temperature. Select a 5-minute, 1-hour, or 8-hour window. The actual history
available is limited by uptime and memory: up to eight hours with PSRAM, or
about five minutes without it. It is not retained across hub reboot.

Use **Download CSV** on the History page, or visit:

```text
http://192.168.4.1/history.csv?min=60
```

The `min` parameter is the requested number of minutes, limited by available
hub history. CSV columns are:

```text
time_utc,epoch_ms,node,voltage_V,current_A,power_W,temp_C,status
```

If the hub clock has not been set, the CSV labels time as elapsed hub time
instead of UTC. Opening the page sets it from the phone; alternatively,
configure `STA_SSID` and `STA_PASS` in `config.h` to let the hub use NTP.
