# bench: compare two lora_star firmware builds on real hardware

Host-side tool (Python 3.9+, stdlib only; uses pyserial if installed, same as `tools/link_debug`).
Serial access is imported from `tools/link_debug/link_debug.py`.

**Important:** the un-instrumented baseline firmware has no `PERF,` lines. With it you get cycle time, answered
ratio, retries, backfill, link%/data%, samples/min, RSSI/SNR, errors/resets and boot airtime, but **CPU busy %,
latency, bytes/packets on air and heap are `n/a`**. For a full comparison flash the instrumented baseline branch
`opt/perf` (not the plain baseline) as A, and the optimised build as B.

## Commands

```
# 1. record (hub + nodes auto-detected from `show`, or give ports)
python3 tools/bench/bench.py capture --label A --minutes 10 [--hub /dev/cu.usbmodem1101] [--nodes /dev/cu.usbmodem1201 ...]
        [--warmup 60] [--no-reboot] [--out DIR] [--git-ref REF]
# 2. one run
python3 tools/bench/bench.py report bench_A_*.jsonl [--json] [--warmup S]
# 3. two runs -> Markdown table (stdout, and --md FILE)
python3 tools/bench/bench.py compare bench_A_*.jsonl bench_B_*.jsonl [--md out.md]
# 4. automated A/B over git refs (flashes the hardware!)
python3 tools/bench/bench.py ab --ref-a opt/perf --ref-b opt/xyz [--minutes 3] --node-index 1 [--id 1] --dry-run
```

`capture`: reboots all boards at start (cold runs, boot lines recorded; `--no-reboot` to skip), turns hub `csv` on
(whatever state it was in), sends `table` every 60 s and at the end, `perf` at the end (the baseline answers
"Unknown command"), `stats` on nodes, then turns `csv` off again. `--minutes` is the *measured* time; `--warmup`
(default 30 s, counted from when all boards finished starting) comes on top and is excluded from the report.
Native-USB boards re-enumerate on reboot; capture re-opens the port automatically. Do not capture while an IDE
serial monitor holds the port.

The run file is JSONL: `{t, port, role, id, line}` per received line, `{..., "sent": cmd}` per command sent, and
`{"meta": {...}}` records (label, git ref, start/final/end times, ports, args).

`ab`: refuses to run if tracked files under `src/` or `lib/` have uncommitted changes. For each ref it creates a
temporary `git worktree`, runs that worktree's `scripts/flash.sh -e lora_star --id N` (answering its prompts with
`--node-index`, the 1-based position of the NODE board in flash.sh's list, which is `/dev/cu.usbmodem*` sorted;
works for the two-board case), waits `--boot-wait` s, captures, removes the worktree, then compares. `--dry-run`
prints every command without touching git or hardware. Flashing takes minutes per ref and needs `pio`.

## Fair-comparison procedure

1. Same physical setup for every run: board placement, antennas, distances, USB power, TX power (`config.h`
   `TX_POWER`), node count and node IDs, same `config.h` radio settings. Do not move anything between A and B.
2. Flash **all boards** (hub and every node) with the same build for a run, so both ends match.
3. Same `--minutes` and `--warmup` for both. `ab` defaults to 3 min measured + 30 s warm-up per run (enough for
   averages, airtime, CPU and latency at a 500 ms cycle); use `--minutes 10` or more when you care about p95/max and
   rare faults (retries, radio resets). A progress bar shows the phase and time left for each run.
4. Run A and B back to back; ideally A-B-A (or A-B-A-B) and compare the two A runs: their difference is the drift
   (RF environment, temperature, other 915 MHz traffic). Treat B-A differences smaller than the A-A drift as noise.
5. Use the same builds' `PERF` capability on both sides (instrumented baseline `opt/perf` as A).
6. Keep the Wi-Fi / web page usage identical (nobody browsing the hub UI in one run only).

## Metrics

| metric | meaning | better |
|---|---|---|
| `cycle_ms.*` | hub-reported duration of a polling cycle (`[HUB] cycle ...  M ms`): mean/p50/p95/max | lower |
| `answered_ratio` | sum answered / sum known nodes over all cycles | higher |
| `retries_per_cycle`, `backfilled_per_cycle` | per cycle (backfill = recovering old samples, a sign of earlier losses) | lower retries |
| `skipped_per_cycle` | healthy nodes skipped by priority polling per cycle (0 on builds without it). On those builds `answered_ratio` counts only the nodes polled that cycle | info |
| `cycles_with_missed`, `out_of_time_cycles` | cycles with a `missed:` list / `RAN OUT OF TIME` | lower |
| `samples_per_min.nodeN` | CSV samples received from node N per measured minute | higher |
| `backfill_fraction` | share of received CSV samples flagged backfill | info |
| `held_fraction` | share of CSV samples the hub filled from a send-on-delta hold (backfill column = 2; 0 on builds without holds) | info |
| `rssi_mean_dbm`, `snr_mean_db` | mean over received CSV rows (mostly environment, no hint) | info |
| `nodeN.link_pct`, `.data_pct`, `.backlog` | from the last `table`: polls answered %, samples received %, node backlog. **Cumulative since hub boot, so they include the warm-up.** | higher / lower backlog |
| `link_pct.mean/min`, `data_pct.mean/min` | across nodes in the final table | higher |
| `radio_error_lines`, `radio_resets`, `watchdog_resets`, `crash_or_brownout_resets` | `[RADIO]`/`[TX]` lines, `resetting radio`, `NOTE: last reset was ...` (all boards, measured window) | lower |
| `boot.*` | airtime/config printed at boot (poll, reply 1 sample / max, per node, full poll time, reply timeout, TX dBm) | lower airtime |
| `perf.<hub|nodeN>.<key>.mean/.max` | PERF gauges (e.g. `loop_busy_pct`, `web_busy_pct`, `heap`, `lat_avg_ms`, `cyc_avg_ms`); `*_avg_ms` keys are weighted by their `*_n` | busy%/latency lower, heap higher |
| `perf.<group>.<key>.sum`, `.per_min` | PERF counters (`*_pkts`, `*_bytes`, `*_air_ms`, `*_bad`, `*_n`, `ooT`, `adc_miss`, `adc_drdy`, `adc_frames`) summed over windows and per minute; only `per_min` of tx_* counters gets a hint | tx lower |
| `latency_avg_ms`, `latency_max_ms` | hub `lat_*` from PERF only; `n/a` on baseline | lower |

PERF lines inside the warm-up, and the one answering the end-of-run `perf` command, are excluded.
`compare` marks changes under 2% as `~same`; blank verdict = no known direction. `n/a` means "not measurable from
this run", never zero.

## Tests

`python3 -m unittest discover tools/bench` (or `python3 -m pytest tools/bench`).
