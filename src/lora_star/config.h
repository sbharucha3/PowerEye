#pragma once
// ============================================================================
//  Shared configuration — must be IDENTICAL on the hub and every node
// ============================================================================

// ---------- Pins: Wio-SX1262 for XIAO ESP32S3 (B2B connector kit) ----------
#define LORA_SCK   7
#define LORA_MISO  8
#define LORA_MOSI  9
#define LORA_NSS   41
#define LORA_DIO1  39
#define LORA_RST   42
#define LORA_BUSY  40
#define LORA_RXEN  38
#define LED_PIN    LED_BUILTIN   // GPIO21, active LOW

// ---------- Radio ----------
#define FREQ_MHZ    915.0   // US915
#define BW_KHZ      500.0
#define SF          7
#define CR          5       // 4/5
#define SYNC_WORD   0x12
#define TX_POWER    10      // dBm. Bench setting (boards a few cm apart overload at 22). SX1262 max is 22 dBm for range tests
#define PA_CURRENT_LIMIT 140.0   // mA, needed for 22 dBm
#define PREAMBLE    8
#define TCXO_V      1.8

// ---------- Polling ----------
#define NET_ID               0x5A   // rejects packets from other networks
#define MAX_NODES            8      // node IDs 1..MAX_NODES
#define CYCLE_MS             500   // hub polls every known node once per cycle
#define MAX_TRIES            3      // polls per node per cycle (1 + 2 retries, if time allows)
#define OFFLINE_AFTER_FAILS  5      // missed cycles in a row before a node gets no retries
#define DISCOVERY_PER_CYCLE  1      // unknown IDs probed each cycle (finds new nodes; each empty probe costs ~73 ms)
// KEY: do not remove or change without asking Tomas (hardware lead). 3 ms was too short for the hub to switch from transmit to receive
// and replies were lost (teammates' polling fix, Nov 30). Hub reply window = reply airtime + this + margin.
#define NODE_REPLY_DELAY_MS  10     // node waits this long before replying (hub RX turnaround)
#define CYCLE_GUARD_MS       30     // keep this much free at the end of each cycle
// Cycle phase: every cycle starts CYCLE_PHASE_MS after a tick of the shared sampling grid (network time), so a
// fresh sample is polled right after it is taken instead of waiting a random part of a cycle. Nodes also take a
// due sample just before replying, so a busy node loop cannot make the poll miss it.
// KEY: do not remove or change without asking Tomas (hardware lead). Cuts sample-to-hub latency from ~200 ms to ~64 ms (bench, Dec 1).
#define CYCLE_PHASE_MS       5
#define NODE_TIMEOUT_MS      15000  // web page shows a node as offline after this
#define NODE_LINK_MS         15000  // node shows LINK_OK / warns "not polled" relative to this
// Priority polling: a healthy node (status exactly "good", caught up, answering, no command pending) is polled
// only every POLL_HEALTHY_EVERY-th cycle; any other node is polled every cycle. 1 = poll everyone every cycle.
#define POLL_HEALTHY_EVERY   1      // OFF by default: latency first (2 = healthy nodes every 2nd cycle, up to +1 cycle of delay)

#define CYCLE_US ((int64_t)CYCLE_MS * 1000)

// ---------- Node sampling and logging ----------
// Every node samples on the SAME time grid (multiples of SAMPLE_MS on the
// hub's clock), so samples from different nodes share identical timestamps.
// Sampling is independent of polling; each reply carries the newest sample
// plus any older samples the hub has not received yet.
#define SAMPLE_MS        1000   // node sampling period
#define BUFFER_SAMPLES   1200   // samples kept on each node (20 min at 1 s, ~24 KB RAM)
#define MAX_PER_REPLY    3      // samples per reply: newest + up to 2 older ones
#define BACKFILL_WINDOW  64     // hub can recover gaps up to 64 samples (~64 s at 1 s)

// ---------- Send-on-delta ("hold runs") ----------
// When the values have not changed, a node sends one "samples R+1..R+k hold the same values as sample R"
// marker (1 byte) instead of repeating every sample. R is the newest sample the hub has with no gaps below
// it, and the hub itself invites a hold (POLL_FLAG_HOLD_OK) only when it knows R's value and time.
// A sample is held only if its status is IDENTICAL to R's (alarms and state changes are never held), it is
// within the deadbands below of R (always compared with R, never chained, so the error is bounded by the
// deadband) and it is sampled on time (a clock realign breaks the run). The hub records held samples as R's
// values at the grid times, so history and charts have no gaps.
// Set all three deadbands to 0 for a lossless mode (exact repeats only). HOLD_ENABLE 0 turns the feature
// off completely (wire format and behaviour identical to before). Same value on hub and every node.
#define HOLD_ENABLE  1
#define HOLD_DV_CV   20     // voltage deadband, 0.01 V units (20 = 0.2 V: inside the AMC3330's ±0.2% gain error at 120 V)
#define HOLD_DI_CA   3      // current deadband, 0.01 A units (3 = 0.03 A: inside the AMC3301's ±0.2% gain error at 15 A)
#define HOLD_DT_C    1      // temperature deadband, whole degrees C (as sent on the wire)
#define HOLD_DF_CHZ  2      // frequency deadband, 0.01 Hz units (2 = 0.02 Hz)
#define HOLD_DTHD_CPCT 20   // voltage/current THD deadband, 0.01 % units (20 = 0.2 percentage points)

// ---------- Hub history ----------
// Stored in the XIAO's 8 MB PSRAM. Enable it: Tools > PSRAM > "OPI PSRAM".
#define HISTORY_SLOTS           9600   // 9600 x 1 s = 2 h 40 min for all nodes (~5.8 MB)
#define HISTORY_SLOTS_NO_PSRAM  100    // fallback if PSRAM is off (100 seconds)

static_assert(MAX_NODES >= 1 && MAX_NODES <= 254, "MAX_NODES must be 1..254");
static_assert(MAX_PER_REPLY >= 1 && MAX_PER_REPLY <= 6, "MAX_PER_REPLY must be 1..6");
static_assert(BUFFER_SAMPLES >= BACKFILL_WINDOW && BUFFER_SAMPLES < 30000, "BUFFER_SAMPLES must be 64..29999");
static_assert((long)MAX_PER_REPLY * SAMPLE_MS > CYCLE_MS,
              "Replies cannot keep up with the sampling rate: raise MAX_PER_REPLY or SAMPLE_MS");

// ---------- Wi-Fi (hub only) ----------
// The hub always creates its own access point. Join it and open http://192.168.4.1
// Opening the page also sets the hub's clock from your phone/laptop.
#define AP_SSID   "LoRa-Hub"
#define AP_PASS   "lorahub123"     // at least 8 characters
// Optional: also join an existing WPA2-Personal network (leave "" to skip).
// If it has internet, the hub sets its clock from NTP. eduroam is not supported.
#define STA_SSID  ""
#define STA_PASS  ""
#define NTP_SERVER "pool.ntp.org"

// ---------- Power / heat ----------
// Moderate settings with headroom: still cooler than the original code
// (the CPU now idles instead of spinning), without cutting it fine.
// ESP32-S3 only runs at 240, 160 or 80 MHz (120 / 200 aren't available).
#define HUB_WIFI_TX_POWER      WIFI_POWER_11dBm   // fine for a phone/iPad in the same room
#define HUB_WIFI_TX_POWER_HOT  WIFI_POWER_8_5dBm  // used automatically if the hub chip gets hot
#define HUB_CPU_MHZ            160                // comfortable for Wi-Fi + web page + radio
#define NODE_CPU_MHZ           80                 // radio only, CPU mostly idle: plenty
#define CHIP_HOT_C             75                 // chip temperature that triggers the hot settings
#define CHIP_COOL_C            65                 // ...and goes back to normal below this

// ---------- Contingencies (self-recovery) ----------
#define WATCHDOG_S               10     // reboot automatically if the main loop hangs this long
#define RADIO_TX_FAILS_REINIT    3      // consecutive TX errors before resetting the radio
#define HUB_SILENT_CYCLES_REINIT 6      // cycles with zero replies (nodes known) before resetting the hub radio
#define NODE_SILENT_MS_REINIT    60000  // node resets its radio if not polled for this long
// KEY: do not remove or change without asking Tomas (hardware lead). At 10 ms the longest replies (3 samples, 58 B) ended after the hub
// stopped listening; the node's backlog then grew and the link fell to 0% answered (Dec 1). 20 ms = 100%.
#define REPLY_TIMEOUT_MARGIN_MS  20    // extra wait for a reply beyond its airtime (covers radio setup on both ends; only costs time when a reply is missing)
#define WIFI_CHECK_MS            10000  // hub re-checks its Wi-Fi this often and restarts it if needed

// ---------- Priority polling checks ----------
// A healthy node is polled at most every POLL_HEALTHY_EVERY cycles. Each poll must still be able to bring back
// the samples produced since the last poll (send-on-delta covers constant runs, but a changing signal needs
// MAX_PER_REPLY >= samples per poll interval).
static_assert(CYCLE_PHASE_MS >= 0 && CYCLE_PHASE_MS < CYCLE_MS, "CYCLE_PHASE_MS must be 0..CYCLE_MS-1");
static_assert(SAMPLE_MS % CYCLE_MS == 0 || CYCLE_MS % SAMPLE_MS == 0,
              "CYCLE_MS and SAMPLE_MS must divide one another so cycles stay locked to the sampling grid");
static_assert(POLL_HEALTHY_EVERY >= 1 && POLL_HEALTHY_EVERY <= 255, "POLL_HEALTHY_EVERY must be 1..255");
static_assert((long)MAX_PER_REPLY * SAMPLE_MS > (long)POLL_HEALTHY_EVERY * CYCLE_MS,
              "A held-back node would produce more samples between polls than one reply can carry: "
              "lower POLL_HEALTHY_EVERY or raise MAX_PER_REPLY");
// Node-side timers that depend on being polled keep room for two missed polls
static_assert(NODE_LINK_MS >= 3L * POLL_HEALTHY_EVERY * CYCLE_MS,
              "NODE_LINK_MS too short for the healthy-node poll interval");
static_assert(NODE_TIMEOUT_MS >= 3L * POLL_HEALTHY_EVERY * CYCLE_MS,
              "NODE_TIMEOUT_MS too short for the healthy-node poll interval");
static_assert(NODE_SILENT_MS_REINIT >= 6L * POLL_HEALTHY_EVERY * CYCLE_MS,
              "NODE_SILENT_MS_REINIT too short for the healthy-node poll interval");
