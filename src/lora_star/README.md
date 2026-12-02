# LoRa Star Network: XIAO ESP32-S3 + Wio-SX1262

A hub-and-nodes LoRa sensor network. One **hub** schedules polls every **1 s** for up to **8 nodes**. Each node samples its sensors every **1 s** on a clock shared across the whole network, so readings from different nodes line up to the same timestamp. The hub serves a self-contained website over its own Wi-Fi; a phone or iPad can view live readings, configure a node hierarchy and local alert thresholds, and archive and export history in its browser.

Every board runs the **same firmware**. Whether a board is the hub or a node, and which node ID it has, is set over Serial and saved in flash.

> The website is embedded in the hub firmware and works locally without internet access. Browser-side alerts and history collection require the page to remain open; the browser does not receive reliable background push notifications from the hub's local HTTP address.

---

## Hardware

| Part | Notes |
|---|---|
| Seeed Studio XIAO ESP32-S3 | One per device. Has 8 MB PSRAM and 8 MB flash. |
| Seeed Wio-SX1262 for XIAO (B2B connector kit) | LoRa radio. Pin defines assume the **kit (B2B connector) version**. If you have the pin-header version, change the `LORA_*` pins in `config.h`. |
| 915 MHz LoRa antenna | Goes on the **Wio-SX1262's** u.FL connector. **Never transmit without an antenna attached.** |
| 2.4 GHz Wi-Fi antenna | **Hub only.** Goes on the **XIAO's** u.FL connector. Nodes don't use Wi-Fi. |

**Antennas:** don't swap the LoRa and Wi-Fi antennas, which costs 10–20 dB. Point every LoRa antenna the same way (vertical is best), keep them clear of metal, batteries and USB cables, and mount them as high as practical. A better, higher antenna on the hub improves every link at once.

---

## Software setup (Arduino IDE 2.x)

1. **Board package:** in Settings, add this to *Additional boards manager URLs*:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   Then open Boards Manager and install **"esp32 by Espressif Systems"** (3.x recommended).
2. **Library:** in Library Manager, install **RadioLib** (by Jan Gromeš).
3. **Board settings** (Tools menu):
   - Board: **XIAO_ESP32S3**
   - USB CDC On Boot: **Enabled**
   - PSRAM: **OPI PSRAM** (required for about 2 h 40 min of hub history; without it the hub keeps about 100 s)
   - Port: `/dev/cu.usbmodem…` (Mac) or `COMx` (Windows)
4. **Open `lora_star/lora_star.ino`.** The folder **must** be named `lora_star`. The other files open as tabs.
5. **Upload.** If the upload hangs or no port shows: hold **B (BOOT)**, plug in USB (or tap **R (RESET)**), release, then upload again and press **R** afterwards.

> Every board must be flashed with the **same `config.h`**. If you change radio, timing or packet settings, reflash **all** boards.

---

## First-time configuration

Open Serial Monitor at **115200 baud**, line ending **Newline**.

**Hub (one board):**
```
role hub
```
**Each node:**
```
role node
id 1        <- unique per node, 1-50
```
Settings are saved in flash and survive reboots. Each node's OLED displays its
saved ID (for example, `NODE 1`) so boards can be identified at a glance.
`show` prints the current config and `help` lists commands.

| Where | Command | What it does |
|---|---|---|
| Any | `role hub` / `role node` | Set the role (board reboots) |
| Any | `id <1-50>` | Set the node ID |
| Any | `show`, `help`, `reboot` | Show config, list commands, reboot |
| Hub | `table` | Table of every node (last columns: `held`, `skipped` = cycles skipped by priority polling) |
| Hub | `csv` | Toggle streaming every sample as CSV: `CSV,time,id,seq,V,A,W,C,status,backfill,rssi,snr`. `backfill` is 0 = live, 1 = backfill, 2 = held (unchanged, see Send-on-delta) |
| Hub | `cmd <id\|all> identify` | Blink a node's LED for 5 s |
| Hub | `cmd <id\|all> reboot` | Reboot a node remotely |
| Node | `stats` | Link and buffer stats |
| Node | `v` | Toggle verbose logging |
| Node | `dump` | Print the node's stored history (up to 1 h) as CSV |

---

## Using the web page (phone / iPad / laptop)

1. Join the Wi-Fi network **`LoRa-Hub`** (password **`lorahub123`**, changeable in `config.h`).
2. Open **http://192.168.4.1** in the browser.
3. Opening the page **sets the hub's clock** from your device. Do this once after each hub boot, or set `STA_SSID`/`STA_PASS` so the hub gets the time from the internet (NTP) instead. eduroam is not supported.

The locally hosted page has **Home**, **Add**, **Alerts**, and **History** sections:
- **Home / Power Map:** live readings and link statistics refresh every second. Click a node in the topology map to inspect it, expand link/sensor details, or edit its name, parent, and local alert targets. Configured voltage, current, frequency, and THD limits drive red out-of-range alerts; the selected node shows the measured value and allowed range, and a dismissible in-page popup appears once per new violation. Offline, trip, clipping, and overcurrent conditions remain independently visible. The system title can be edited by double-clicking it. Registered nodes stay visible while offline.
- **Add:** register discovered nodes and name them for the map. Every device is a node; optionally choose **No parent** or another registered node to build the map hierarchy. All nodes use the same circular map marker.
- **Alerts:** set per-node voltage/current targets with an editable tolerance (default ±5%), a frequency band, and separate maximum voltage/current THD percentages. Alert targets and history are local to this phone/browser. The node's built-in 120 V nominal band is shown on its OLED only; browser out-of-range alerts use the limits configured here.
- **History:** while open, the page syncs hub samples into this device's IndexedDB archive. View the last 24 hours or all locally archived time, and download CSV for either range. The archive is per-browser and collecting stops when the page is closed.

**Keeping data safe on iPhone/iPad:**
- **Add the page to your Home Screen** (Share → Add to Home Screen). Safari can otherwise delete site data after about 7 days without a visit.
- **Settings → Display → Auto-Lock → Never** if you want live saving with no gaps.
- If the page closes, it can catch up on reopening only for samples still in the hub's in-memory history (about 2 h 40 min with PSRAM at 1 s sampling); hub history is lost on reboot.
- Turn off Auto-Join for other nearby Wi-Fi networks, because iOS may leave a network that has no internet.
- **Export CSV regularly.** The browser storage is not a backup.
- Keep regular CSV exports as a backup. Browser storage is not a backup.

**CSV format** (one row per node per timestamp; pivot on `epoch_ms` to put nodes side by side):
```
time_utc,epoch_ms,node,voltage_V,current_A,power_W,temp_C,status
```

---

## How it works

```
Every 1 s cycle:
 hub -> POLL(node 1, network clock, "samples I already have")  -> node 1 -> REPLY(newest + missing samples)
 hub -> POLL(node 2, ...)                                       -> node 2 -> REPLY(...)
 ...  then retries for nodes that didn't answer, while time remains
```

- **Polling, no collisions.** Only one radio transmits at a time. A node only speaks when polled. Missed nodes are retried later in the same cycle (up to 3 tries).
- **Discovery.** Each cycle the hub also tries `DISCOVERY_PER_CYCLE` unused IDs (default 1), so new nodes join automatically within MAX_NODES cycles. Each empty probe costs a poll plus a full reply timeout (~73 ms), so keep this low.
- **Shared clock.** Every poll carries the hub's clock, and nodes sync to within a few ms. All nodes sample on the same `SAMPLE_MS` grid, so timestamps match exactly across nodes.
- **Cycle phase.** Hub cycles start `CYCLE_PHASE_MS` (5 ms) after a grid tick (`CYCLE_MS` and `SAMPLE_MS` must divide one another), and a node takes any due sample right before it replies. A fresh sample therefore reaches the hub in roughly one poll's time plus its position in the poll order, instead of waiting a random part of a cycle (measured before this change: ~200 ms at a 500 ms cycle, ~705 ms at 1000 ms).
- **Node logging and backfill.** Each node keeps 1200 samples (about 20 min at 1 s) in RAM. Each poll tells the node what the hub already has, and the reply carries the newest sample plus older missing ones. Gaps of up to 64 samples (about 64 s) are recovered automatically, and the node buffer is available via `dump`.
- **Send-on-delta (hold runs).** When a node's values have not changed it does not repeat them: if the hub's poll carries `POLL_FLAG_HOLD_OK` (hub has no gaps and knows the value and time of its newest contiguous sample R), the reply is a `0xD6` packet with a 1-byte "samples R+1..R+k hold the same values as R" marker (k up to 255, so a 64-sample constant backlog is recovered in one reply instead of ~22). Held means: identical `status`, voltage/current/whole-degree temperature within `HOLD_DV_CV` / `HOLD_DI_CA` / `HOLD_DT_C` of R (always compared with R, never chained), and sampled on time (a clock realign ends the run). The hub fills history, charts and CSV with R's values at the grid times, so there are no gaps; `table` and `/api/nodes` show a `held` count. Defaults 0.2 V / 0.03 A / 1 °C sit inside the isolation amplifiers' ±0.2% gain error, so a held value is as good as a fresh one within the sensor's own accuracy; `HOLD_DV_CV`/`HOLD_DI_CA`/`HOLD_DT_C` = 0 gives exact repeats only (rarely triggers, since readings jitter by a few hundredths); `HOLD_ENABLE 0` restores the previous behaviour. Same setting on hub and nodes.
- **Priority polling.** To save airtime, a healthy node is polled only every `POLL_HEALTHY_EVERY`-th cycle (default 1 = OFF: every node every cycle, because latency comes first; set 2 to trade up to one cycle of extra delay for healthy nodes against half their airtime). Healthy means: tracked by the hub, answered its last poll, no backlog, latest status exactly "good" (bit0 only; bad, trip, no-input or unknown are never healthy), status unchanged in its last reply, and no command pending for it. Healthy nodes are polled on their own phase, `(cycle + id) % POLL_HEALTHY_EVERY == 0`, so they spread over the cycles instead of all landing in one; a node not polled for `POLL_HEALTHY_EVERY` cycles is polled regardless. Every other known node is polled every cycle, with the usual same-cycle retries; discovery probing is unchanged. Skipped nodes are not counted as missed (no `failStreak`, no `missed:` entry, and a cycle with no polls does not count toward the hub radio reset). The decision is the pure function `pollDue()` in `pollsched.h`. Cost: a healthy node's newest sample reaches the hub up to `POLL_HEALTHY_EVERY` cycles late (the samples themselves are not lost: each poll brings back everything since the last one). The build checks that one reply can carry the samples of a skip interval (`MAX_PER_REPLY * SAMPLE_MS > POLL_HEALTHY_EVERY * CYCLE_MS`) and that the node's "not polled" / link / radio-reset timers (`NODE_LINK_MS`, `NODE_SILENT_MS_REINIT`) leave room for the longer interval. `table` and `/api/nodes` show a per-node `skipped` count, and the `[HUB] cycle` log line ends with ` | skipped N` when N > 0 (hub `PERF` has `skip_n`). In that line, `A/K answered` counts only the K known nodes polled that cycle, so skipped nodes don't look like misses (with `POLL_HEALTHY_EVERY 1`, K is every known node, as before).
- **Hub history.** Up to 9600 one-second slots (about 2 h 40 min) with PSRAM, or about 100 s without it. The phone periodically copies this in-memory data into its own browser archive.
- **Frequency and THD.** Each node fits its 0.6 s voltage/current window (`WaveformAnalysis.cpp`) for line frequency and voltage/current THD; they travel in every sample (15-byte samples, reply types `0xD5`/`0xD6`; `0xFFFF` = not available) and are part of the hold rule (`HOLD_DF_CHZ`, `HOLD_DTHD_CPCT`). The fit's cost per window shows as `ana_us_max` in the node's `PERF` line.
- **Web page.** Edit `web_page.h` as before. The PlatformIO build gzips it (`scripts/gzip_web_page.py` → generated, git-ignored `web_page_gz.h`) and the hub serves it from flash with `Content-Encoding: gzip`: ~17.5 KB instead of ~62 KB per load, and no RAM copy of the page. If you build outside PlatformIO (Arduino IDE) in a checkout that has a leftover `web_page_gz.h`, delete it first or the hub serves the stale page. All nodes and the hub must run the same firmware: a node on the old 9-byte-sample format just looks like it is not answering.
- **Self-recovery.**
  - A watchdog reboots the board if the code hangs for 10 s.
  - The radio is reset after repeated TX errors, after 6 cycles with no replies (hub), or after 60 s without being polled (node).
  - The hub restarts its Wi-Fi if it drops, and lowers Wi-Fi power if its chip goes over 75 °C.
  - On boot, each board prints why it last reset (watchdog, brownout or crash).

**Radio:** 915 MHz, SF7, 500 kHz BW, CR 4/5, 10 dBm bench setting. The hub schedules a 1 s cycle and retries unanswered nodes when time allows. Both the hub and the nodes print the real timing at boot and warn if the network won't fit.

---

## Files

| File | Contents |
|---|---|
| `config.h` | **All tunable settings:** pins, radio, timing, buffer sizes, Wi-Fi, power, recovery |
| `protocol.h` | Packet types, flags and data structures |
| `sample.h` | `SensorData` (where sensor fields live) and the node's `Stored` entry |
| `codec.h` | Over-the-air wire format (poll, reply, hold reply) |
| `seqtrack.h`, `hold.h`, `nodesel.h`, `pollsched.h` | Pure logic (hub sequence window and hold bookkeeping; node hold runs and reply selection; priority polling decision and end-of-cycle accounting), unit-tested natively with `pio test -e native` |
| `lora_star.ino` | Shared setup and loop, radio helpers, Serial commands, watchdog |
| `hub.ino` | Polling state machine, backfill tracking, clock, history, web API, Wi-Fi |
| `perf.h` | Performance instrumentation (the `PERF` line, see below). Observational only |
| `node.ino` | Sampling, ring buffer, poll replies, **`readSensors()`** |
| `web_page.h` | The web page (HTML/JS, self-contained, no internet needed) |

**Hub web API:** `/api/nodes` (live, including frequency and voltage/current THD where available), `/api/devices` and `/api/device` (map registry), `/api/sync?from=<slot>` (phone archive sync), `/api/history?m=w&min=60` (hub history data), `/history.csv?min=480`, `/api/time?ms=<epoch>`, `/api/cmd?id=<n|all>&c=identify|reboot`.

---

## Key settings (`config.h`)

| Setting | Default | Trade-off |
|---|---|---|
| `SF` | 7 | +1 gives about +2.5 dB range but 2× airtime, so about half as many nodes per cycle |
| `BW_KHZ` | 500 | Lower gives more range but more airtime (125 kHz runs into US channel-hopping rules) |
| `TX_POWER` | 22 dBm | Max. Lower saves power. |
| `MAX_NODES` | 8 | More nodes need more of each cycle |
| `CYCLE_MS` | 500 | Longer leaves room for more nodes or slower radio settings; must divide `SAMPLE_MS` (or be a multiple of it) |
| `SAMPLE_MS` | 1000 | Faster sampling needs a higher `MAX_PER_REPLY` (the build checks this) |
| `POLL_HEALTHY_EVERY` | 1 | Healthy nodes are polled every Nth cycle (1 = all, every cycle). Saves airtime; their newest sample is up to N cycles old at the hub. The build checks it against `MAX_PER_REPLY` and the node timers |
| `MAX_TRIES` | 3 | Retries per node per cycle |
| `BUFFER_SAMPLES` | 1200 | Node history (20 min at 1 s) |
| `HISTORY_SLOTS` | 9600 | Hub history (2 h 40 min at 1 s, ~5.8 MB PSRAM) |
| `HUB_WIFI_TX_POWER` | 11 dBm | Raise to `WIFI_POWER_15dBm` if the page drops out |
| `HUB_CPU_MHZ` / `NODE_CPU_MHZ` | 160 / 80 | The ESP32-S3 only supports 240, 160 or 80 |
| `REPLY_TIMEOUT_MARGIN_MS` | 20 | Extra wait for a reply beyond its airtime |

---

## Reading the metrics

| Metric | Meaning | Healthy |
|---|---|---|
| RSSI (dBm) | Signal strength | Above −105 (limit is about −117 at SF7/500 kHz). −60 at a few hundred m in line of sight is normal. |
| SNR (dB) | Signal above noise | Above +5. Below −7 starts losing packets. |
| Link % | Polls answered | Above 90%. Retries and backfill cover the rest. |
| Data % | Samples that reached the hub, including backfill | About 100% |
| Backlog | Samples still waiting on a node | Near 0, shrinking after an outage |
| Chip °C | ESP32-S3 temperature | 40–60 °C normal, highlighted at 75 °C or more |
| `R` count | Times a node reset its radio | 0. A count that keeps rising means a weak link or a hardware issue. |

**Troubleshooting:**

| Symptom | Things to check |
|---|---|
| One node is always missing | Its antenna, placement or height |
| Many nodes miss in the same cycle | Interference or the hub. Check hub radio resets on the page. |
| `Radio init failed` | Module seating, pin defines |
| `brownout` on boot | Power supply or cable too weak for 22 dBm TX |

---

## Performance monitoring

Every 10 s, and whenever you type `perf`, each board prints one line starting with `PERF,` made of `key=value` pairs (integers unless noted; keys that do not apply to the role/build are omitted). `perf off` / `perf on` stop/restart the periodic print (default on). Counters cover the window since the previous PERF line and reset after each print (`win_ms` is the real length); `heap_min` and the `stk_*` marks are lifetime. Times are wall-clock, so they include preemption by other tasks and interrupts.

Example (made-up values, hub):
`PERF,role=hub,id=0,up_s=812,win_ms=10001,loop_busy_pct=3.2,loop_max_us=18400,loop_cpu_pct=2.2,web_busy_pct=0.4,web_max_us=21000,heap=152340,heap_min=140112,heap_blk=110580,psram=7890123,stk_loop=5120,stk_web=4980,tx_pkts=2,tx_bytes=18,tx_air_ms=102,tx_err=0,rx_pkts=2,rx_bytes=40,rx_air_ms=150,rx_bad=0,lat_n=2,lat_avg_ms=640,lat_max_ms=655,cyc_n=2,cyc_avg_ms=330,cyc_max_ms=341,ooT=0,skip_n=1`

| Keys | Meaning |
|---|---|
| `role` (hub/node/standalone), `id`, `up_s`, `win_ms` | Identity, uptime, window length |
| `loop_busy_pct`, `loop_max_us` | Time in `loop()` excluding the trailing `delay(1)`; worst single pass |
| `loop_cpu_pct` | `loop_busy_pct` minus the time `radio.transmit()` blocks for the TX airtime (lora_star only): the real CPU share |
| `sense_busy_pct`, `sense_max_us` | Sense task (core 0) time awake (from a DRDY/timeout wake to waiting again); worst stretch (the end-of-window RMS + LEDs + OLED counts as one) |
| `adc_drdy`, `adc_frames`, `adc_miss` | DRDY interrupts, frames actually read, `max(0, drdy - frames)` (samples lost while the task was busy) |
| `rms_us_max`, `oled_us_max`, `led_us_max`, `ana_us_max` | Worst window RMS compute, `drawRows()`, `ledTick()`, waveform analysis (frequency + THD) |
| `web_busy_pct`, `web_max_us` | Hub only: time inside `server.handleClient()` |
| `heap`, `heap_min`, `heap_blk`, `psram` | Free heap, lowest free heap ever, largest free 8-bit block, free PSRAM (if present) |
| `stk_loop`, `stk_sense`, `stk_web` | Minimum free stack ever, in bytes (ESP-IDF FreeRTOS `uxTaskGetStackHighWaterMark` already returns bytes) |
| `tx_pkts`, `tx_bytes`, `tx_air_ms`, `tx_err` | Successful transmits, bytes, sum of `getTimeOnAir()`, failed transmits |
| `rx_pkts`, `rx_bytes`, `rx_air_ms`, `rx_bad` | Packets read, bytes, airtime, reads that failed/bad CRC (`radioRead` returned -1) |
| `lat_n`, `lat_avg_ms`, `lat_max_ms` | Hub only: delivery latency of the newest (non-backfill) sample of each reply = network time at reception minus the sample's reconstructed timestamp |
| `cyc_n`, `cyc_avg_ms`, `cyc_max_ms`, `ooT` | Hub only: polling cycles ended, their durations, how many ended "out of time" |
| `skip_n` | Hub only: node polls skipped by priority polling in the window |

`node_standalone` prints the sense-side subset (`role=standalone`).

---

## To do / next steps

- [ ] **First compile and hardware test** (1 hub + 1 node, then 3–5 nodes)
- [ ] Calibrate the real sensing front-end before treating its line-equivalent voltage/current and harmonic measurements as production values
- [ ] Range test outdoors and indoors; tune `SF` / antenna placement
- [ ] Optional: persist hub history to flash or microSD so it survives hub power loss
- [ ] Optional: battery operation and sleep on nodes
- [ ] Confirm US regulatory requirements before any product use (915 MHz, 500 kHz, 22 dBm)

**Note:** the radio messages have changed several times during development. Boards running older builds will not talk to this version, so reflash everything.

## KEY settings (do not remove or change without asking Tomas)

Each is marked `KEY:` in the code with the reason. Changing one has broken the link before.

| Where | What | Why |
|---|---|---|
| `config.h` `NODE_REPLY_DELAY_MS 10` | node waits 10 ms after the poll | at 3 ms the hub was not back in receive yet |
| `node.ino` reply timing | delay counted from the poll's end (`rxUs`), not after processing | processing (~10 ms) plus 10 ms pushed long replies past the hub's window: 0% answered |
| `config.h` `REPLY_TIMEOUT_MARGIN_MS 20` | hub listens reply airtime + 10 + 20 ms | at 10 ms, 58-byte replies were missed and the backlog never recovered |
| `config.h` `CYCLE_PHASE_MS`, `hub.ino` `nextCycleAlignedUs`, `node.ino` `nodeSampleIfDue()` before replying | cycles locked to the sampling grid | latency ~200 ms -> ~64 ms |
| `codec.h` `SAMPLE_BYTES`, `protocol.h` reply types | wire format | hub and all nodes must match; bump the types on any layout change and reflash every board |
| `hold.h` `HoldAnchor` | hold base | prevents drift across hold runs |
| `hub.ino` `handleRoot` (send_P + gzip) | page served from flash | `server.send(INDEX_HTML)` copies 62 KB into RAM per request |
| `hub.ino` `SYNC_REWIND` | phone sync rewind covers 255 held samples | otherwise the phone keeps stale rows |
| `PowerEyeSense.cpp` `oledReady()` | skip a missing OLED | otherwise I2C timeouts stall sensing and the node reports 0 V / 0 A |
