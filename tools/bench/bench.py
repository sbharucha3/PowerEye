#!/usr/bin/env python3
"""Benchmark two lora_star firmware builds on real hardware.

  bench.py capture --label A --minutes 10          record hub (+ nodes) serial output to a .jsonl run file
  bench.py report  run_A.jsonl [--json]            summary of one run
  bench.py compare run_A.jsonl run_B.jsonl [--md F]  Markdown table, A vs B, with better/worse hints
  bench.py ab --ref-a REF --ref-b REF --minutes 10 --node-index 1   flash + capture + compare both refs

See tools/bench/README.md for the fair-comparison procedure. Serial access is reused from
tools/link_debug/link_debug.py (pyserial if installed, termios otherwise). Python 3.9+.
"""
import argparse, json, math, os, re, shutil, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))

# ------------------------------------------------------------------ parsing
RX_CYCLE = re.compile(r"^\[HUB\] cycle (\d+): (\d+)/(\d+) answered, (\d+) retries, (\d+) backfilled, (\d+) ms(.*)$")
RX_SKIPPED = re.compile(r"\| skipped (\d+)")   # priority-polling builds
RX_MISSED = re.compile(r"\|\s*missed:\s*([\d ]*)")
RX_TABLE_HDR = re.compile(r"^\s*ID\s+seen\(s\)")
RX_TABLE_ROW = re.compile(r"^\s*(\d+)\s+([\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+"
                          r"(-?[\d.]+)\s+(-?\d+)\s+([\d.]+)%\s+([\d.]+)%\s+(\d+)(?:\s+(\d+))?(?:\s+(\d+))?\s*$")   # + held, skipped (optimized builds)
RX_ROLE = re.compile(r"^Role : (HUB|NODE)(?:\s+ID: (\d+))?")
RX_AIR = re.compile(r"^Airtime: poll ([\d.]+) ms \| reply ([\d.]+) ms \(1 sample\) to ([\d.]+) ms \((\d+) samples\)")
RX_PERNODE = re.compile(r"^Per node ~([\d.]+) ms\. Polling (\d+) nodes takes ~([\d.]+) s of each ([\d.]+) s cycle")
RX_TIMEOUT = re.compile(r"^Reply timeout ([\d.]+) ms\. HUB running")
RX_RESET = re.compile(r"^NOTE: last reset was a (.+)")
RX_RADIO = re.compile(r"^\[(RADIO|TX)\] (.+)")
RX_CSVMODE = re.compile(r"^CSV output (ON|OFF)")
RX_RADIOCFG = re.compile(r"^Radio: ([\d.]+) MHz, BW (\d+) kHz, SF(\d+), CR 4/(\d+), (-?\d+) dBm")
RX_POLLCFG = re.compile(r"^Poll : every (\d+) ms")

COUNTER_SUFFIX = ("_pkts", "_bytes", "_air_ms", "_bad", "_n")
COUNTER_KEYS = ("ooT", "adc_miss", "adc_drdy", "adc_frames")
PERF_SKIP = {"role", "id", "up_s", "win_ms"}


def parse_cycle(line):
    m = RX_CYCLE.match(line)
    if not m:
        return None
    rest = m.group(7)
    mm = RX_MISSED.search(rest)
    return {"cycle": int(m.group(1)), "answered": int(m.group(2)), "known": int(m.group(3)),
            "retries": int(m.group(4)), "backfilled": int(m.group(5)), "ms": int(m.group(6)),
            "missed": [int(x) for x in mm.group(1).split()] if mm else [],
            "out_of_time": "RAN OUT OF TIME" in rest,
            "skipped": int(RX_SKIPPED.search(rest).group(1)) if RX_SKIPPED.search(rest) else 0}


def parse_csv_line(line):
    """CSV,<time>,<id>,<seq>,V,A,W,C,status,backfill,rssi,snr -> dict, or None (header / malformed).
    backfill column: 0 = live, 1 = backfill, 2 = held (send-on-delta builds: value repeated by the hub)."""
    if not line.startswith("CSV,"):
        return None
    p = line.rstrip().split(",")
    if len(p) != 12:
        return None
    try:
        return {"time": p[1], "id": int(p[2]), "seq": int(p[3]), "V": float(p[4]), "A": float(p[5]),
                "W": float(p[6]), "C": float(p[7]), "status": int(p[8]), "backfill": int(p[9]) == 1, "held": int(p[9]) == 2,
                "rssi": float(p[10]), "snr": float(p[11])}
    except ValueError:
        return None


def parse_table_row(line):
    m = RX_TABLE_ROW.match(line)
    if not m:
        return None
    g = m.groups()
    return {"id": int(g[0]), "seen_s": float(g[1]), "rssi": float(g[6]), "snr": float(g[7]),
            "node_rssi": int(g[8]), "link_pct": float(g[9]), "data_pct": float(g[10]), "backlog": int(g[11]),
            "held": int(g[12]) if g[12] is not None else None, "skipped": int(g[13]) if g[13] is not None else None}


def _num(s):
    try:
        return int(s)
    except ValueError:
        try:
            return float(s)
        except ValueError:
            return s


def parse_perf(line):
    """'PERF,k=v,k=v' -> dict (numbers converted), or None."""
    if not line.startswith("PERF,"):
        return None
    d = {}
    for part in line.rstrip().split(",")[1:]:
        if "=" in part:
            k, v = part.split("=", 1)
            d[k.strip()] = _num(v.strip())
    return d or None


def is_counter(key):
    return key.endswith(COUNTER_SUFFIX) or key in COUNTER_KEYS


def aggregate_perf(samples):
    """samples: list of PERF dicts of one group. Returns flat {key.suffix: value}.
    Counters -> .sum and .per_min; other numeric keys -> .mean and .max (keys ending _avg_ms with a matching
    _n counter use a sample-count weighted mean)."""
    out = {}
    keys = []
    for s in samples:
        for k, v in s.items():
            if k not in PERF_SKIP and isinstance(v, (int, float)) and k not in keys:
                keys.append(k)
    win_s = sum(s["win_ms"] for s in samples if isinstance(s.get("win_ms"), (int, float))) / 1000.0
    out["windows"] = len(samples)
    for k in keys:
        vals = [(s[k], s) for s in samples if isinstance(s.get(k), (int, float))]
        if is_counter(k):
            tot = sum(v for v, _ in vals)
            out[k + ".sum"] = tot
            out[k + ".per_min"] = tot / (win_s / 60.0) if win_s > 0 else None
        else:
            mean = sum(v for v, _ in vals) / len(vals)
            if k.endswith("_avg_ms"):
                nk = k[:-len("_avg_ms")] + "_n"
                w = [(v, s.get(nk)) for v, s in vals if isinstance(s.get(nk), (int, float))]
                if w and sum(x for _, x in w) > 0:
                    mean = sum(v * x for v, x in w) / sum(x for _, x in w)
            out[k + ".mean"] = mean
            out[k + ".max"] = max(v for v, _ in vals)
    return out


# ------------------------------------------------------------------ run files
def load_run(path):
    """Returns (meta, records). meta merges every {'meta': {...}} record; records have a 'line'."""
    meta, recs = {}, []
    with open(path) as fh:
        for raw in fh:
            raw = raw.strip()
            if not raw:
                continue
            try:
                r = json.loads(raw)
            except json.JSONDecodeError:
                continue
            if "meta" in r:
                meta.update(r["meta"])
            elif "line" in r and "t" in r:
                recs.append(r)
    return meta, recs


def percentile(vals, p):
    if not vals:
        return None
    s = sorted(vals)
    k = (len(s) - 1) * p / 100.0
    lo, hi = int(math.floor(k)), int(math.ceil(k))
    return s[lo] + (s[hi] - s[lo]) * (k - lo)


def mean(vals):
    return sum(vals) / len(vals) if vals else None


def compute_metrics(meta, recs, warmup_s=None):
    """Flat ordered dict name -> number/str/None. None means not available (printed as n/a)."""
    M = {}
    if not recs:
        return M
    t_first = min(r["t"] for r in recs)
    t_start = meta.get("start_time", t_first)
    if warmup_s is None:
        warmup_s = meta.get("warmup_s", 0)
    t_meas = t_start + warmup_s
    t_final = meta.get("final_t")
    t_last = max(r["t"] for r in recs)
    t_end = t_final if t_final else t_last

    # which port is the hub?
    port_role = {}
    for r in recs:
        m = RX_ROLE.match(r["line"])
        if m:
            port_role[r["port"]] = m.group(1)
    for p, role in (meta.get("roles") or {}).items():
        port_role.setdefault(p, role)

    def role_of(r):
        return r.get("role") or port_role.get(r["port"])

    hub = [r for r in recs if role_of(r) == "HUB"]
    win = [r for r in recs if r["t"] >= t_meas]
    M["run.label"] = meta.get("label")
    M["run.git_ref"] = meta.get("git_ref")
    M["run.measured_min"] = max(0.0, (t_end - t_meas)) / 60.0
    M["run.warmup_s"] = warmup_s

    # --- boot airtime (any time: printed once per boot; use last seen on hub, else any board)
    boot = {}
    for r in (hub or recs):
        for rx, names in ((RX_AIR, ("poll_air_ms", "reply1_air_ms", "replymax_air_ms", "max_per_reply")),
                          (RX_PERNODE, ("per_node_ms", "max_nodes", "full_poll_s", "cycle_s")),
                          (RX_TIMEOUT, ("reply_timeout_ms",)),
                          (RX_RADIOCFG, ("freq_mhz", "bw_khz", "sf", "cr", "tx_dbm")),
                          (RX_POLLCFG, ("cycle_cfg_ms",))):
            m = rx.match(r["line"])
            if m:
                for n, v in zip(names, m.groups()):
                    boot[n] = float(v)
    for n in ("poll_air_ms", "reply1_air_ms", "replymax_air_ms", "per_node_ms", "full_poll_s", "reply_timeout_ms",
              "tx_dbm", "sf", "bw_khz", "max_nodes"):
        M["boot." + n] = boot.get(n)

    # --- hub cycles
    cycles = [(r["t"], parse_cycle(r["line"])) for r in hub if r["t"] >= t_meas]
    cycles = [(t, c) for t, c in cycles if c]
    n = len(cycles)
    ms = [c["ms"] for _, c in cycles]
    M["cycles"] = n
    M["cycle_ms.mean"] = mean(ms)
    M["cycle_ms.p50"] = percentile(ms, 50)
    M["cycle_ms.p95"] = percentile(ms, 95)
    M["cycle_ms.max"] = max(ms) if ms else None
    known = sum(c["known"] for _, c in cycles)
    M["answered_ratio"] = (sum(c["answered"] for _, c in cycles) / known) if known else None
    M["retries_per_cycle"] = (sum(c["retries"] for _, c in cycles) / n) if n else None
    M["backfilled_per_cycle"] = (sum(c["backfilled"] for _, c in cycles) / n) if n else None
    M["skipped_per_cycle"] = (sum(c["skipped"] for _, c in cycles) / n) if n else None
    M["cycles_with_missed"] = sum(1 for _, c in cycles if c["missed"]) if n else None
    M["out_of_time_cycles"] = sum(1 for _, c in cycles if c["out_of_time"]) if n else None

    # --- CSV samples
    csv = [(r["t"], parse_csv_line(r["line"])) for r in hub if r["t"] >= t_meas]
    csv = [(t, c) for t, c in csv if c]
    minutes = M["run.measured_min"]
    M["samples.total"] = len(csv) if (csv or n) else None
    ids = sorted({c["id"] for _, c in csv})
    for i in ids:
        cnt = sum(1 for _, c in csv if c["id"] == i)
        M["samples_per_min.node%d" % i] = cnt / minutes if minutes > 0 else None
    M["samples_per_min.total"] = len(csv) / minutes if (minutes > 0 and (csv or n)) else None
    M["backfill_fraction"] = (sum(1 for _, c in csv if c["backfill"]) / len(csv)) if csv else None
    M["held_fraction"] = (sum(1 for _, c in csv if c["held"]) / len(csv)) if csv else None
    M["rssi_mean_dbm"] = mean([c["rssi"] for _, c in csv])
    M["snr_mean_db"] = mean([c["snr"] for _, c in csv])

    # --- final table (cumulative since hub boot, so it includes warmup)
    last_rows = {}
    cur = None
    for r in hub:
        if r["t"] > t_end + 30:        # allow the end-of-run 'table' reply just after final_t
            break
        if RX_TABLE_HDR.match(r["line"]):
            cur = {}
            last_rows = cur if cur is not None else last_rows
            continue
        row = parse_table_row(r["line"])
        if row and cur is not None:
            cur[row["id"]] = row
    for i, row in sorted(last_rows.items()):
        M["node%d.link_pct" % i] = row["link_pct"]
        M["node%d.data_pct" % i] = row["data_pct"]
        M["node%d.backlog" % i] = row["backlog"]
    if last_rows:
        M["link_pct.mean"] = mean([x["link_pct"] for x in last_rows.values()])
        M["data_pct.mean"] = mean([x["data_pct"] for x in last_rows.values()])
        M["link_pct.min"] = min(x["link_pct"] for x in last_rows.values())
        M["data_pct.min"] = min(x["data_pct"] for x in last_rows.values())
    else:
        for k in ("link_pct.mean", "data_pct.mean", "link_pct.min", "data_pct.min"):
            M[k] = None

    # --- errors / resets (all boards, measured window)
    radio_err = reinit = wdt = other_reset = 0
    for r in win:
        m = RX_RADIO.match(r["line"])
        if m:
            radio_err += 1
            if "resetting radio" in m.group(2):
                reinit += 1
        m = RX_RESET.match(r["line"])
        if m:
            if "watchdog" in m.group(1):
                wdt += 1
            else:
                other_reset += 1
    M["radio_error_lines"] = radio_err
    M["radio_resets"] = reinit
    M["watchdog_resets"] = wdt
    M["crash_or_brownout_resets"] = other_reset
    M["hub_warnings"] = sum(1 for r in win if r["line"].startswith("[HUB]") and
                            ("warning" in r["line"] or "down" in r["line"]))

    # --- PERF (only inside measured window and before the end-of-run 'perf' command)
    groups = {}
    for r in recs:
        if r["t"] < t_meas or (t_final and r["t"] > t_final):
            continue
        p = parse_perf(r["line"])
        if not p:
            continue
        role = str(p.get("role") or role_of(r) or "?").lower()
        g = role if role == "hub" else "%s%s" % (role, p.get("id", ""))
        groups.setdefault(g, []).append(p)
    M["perf.available"] = bool(groups)
    for g in sorted(groups):
        for k, v in aggregate_perf(groups[g]).items():
            M["perf.%s.%s" % (g, k)] = v
    # headline latency / CPU, explicitly n/a without PERF
    M["latency_avg_ms"] = M.get("perf.hub.lat_avg_ms.mean")
    M["latency_max_ms"] = M.get("perf.hub.lat_max_ms.max")
    return M


# ------------------------------------------------------------------ formatting
def fmt(v):
    if v is None:
        return "n/a"
    if isinstance(v, bool):
        return "yes" if v else "no"
    if isinstance(v, float):
        if abs(v) >= 1000:
            return "%.0f" % v
        return ("%.3f" % v).rstrip("0").rstrip(".") if abs(v) < 10 else "%.2f" % v
    return str(v)


def report_text(M):
    lines = []
    sections = [
        ("Run", lambda k: k.startswith("run.")),
        ("Hub cycles", lambda k: k.startswith(("cycle", "answered", "retries", "backfilled", "skipped", "out_of", "cycles"))),
        ("Delivery", lambda k: k.startswith(("samples", "backfill_fraction", "held_fraction", "rssi", "snr", "node", "link_pct", "data_pct"))),
        ("Faults", lambda k: k.startswith(("radio", "watchdog", "crash", "hub_warn"))),
        ("Boot airtime / config", lambda k: k.startswith("boot.")),
        ("Latency (needs PERF)", lambda k: k.startswith("latency")),
        ("PERF aggregates", lambda k: k.startswith("perf.")),
    ]
    seen = set()
    for title, pred in sections:
        ks = [k for k in M if pred(k) and k not in seen]
        if not ks:
            continue
        lines.append("== %s ==" % title)
        w = max(len(k) for k in ks)
        for k in ks:
            seen.add(k)
            lines.append("  %-*s  %s" % (w, k, fmt(M[k])))
        lines.append("")
    if not M.get("perf.available"):
        lines.append("NOTE: no PERF lines in this run (un-instrumented firmware): CPU busy, latency and bytes on air are n/a.")
    return "\n".join(lines)


# ------------------------------------------------------------------ compare
LOWER = ("cycle_ms", "retries_per_cycle", "out_of_time", "cycles_with_missed", "radio_", "watchdog", "crash_",
         "hub_warnings", "boot.poll_air", "boot.reply", "boot.per_node", "boot.full_poll", "latency", "busy_pct",
         "tx_air_ms", "tx_bytes", "tx_pkts", "_bad", "ooT", "loop_max_us", "backlog", "lat_", "cyc_", "adc_miss")
HIGHER = ("answered_ratio", "link_pct", "data_pct", "samples_per_min", "samples.total", "heap")


def direction(key):
    """'lower', 'higher' or None for a metric name."""
    if key.startswith("run.") or key.endswith((".windows", "_n.sum", "_n.per_min", "_n.mean", "_n.max")):
        return None
    if key.endswith(".sum"):            # per_min is the comparable form
        return None
    for pat in HIGHER:
        if pat in key:
            return "higher"
    for pat in LOWER:
        if pat in key:
            return "lower"
    return None


def verdict(key, a, b, tol=0.02):
    d = direction(key)
    if d is None or not isinstance(a, (int, float)) or not isinstance(b, (int, float)):
        return ""
    if a == b or (a != 0 and abs(b - a) / abs(a) < tol):
        return "~same"
    better = (b < a) if d == "lower" else (b > a)
    return "better" if better else "worse"


def compare_rows(MA, MB):
    keys = [k for k in MA] + [k for k in MB if k not in MA]
    rows = []
    for k in keys:
        a, b = MA.get(k), MB.get(k)
        if k.startswith("run.label") or k.startswith("run.git_ref") or k == "perf.available":
            continue
        if isinstance(a, str) or isinstance(b, str):
            continue
        if a is None and b is None:
            continue
        if isinstance(a, (int, float)) and isinstance(b, (int, float)):
            diff = b - a
            pct = ("%+.1f%%" % (100.0 * diff / a)) if a not in (0, 0.0) else "n/a"
            chg = "%s (%s)" % (("%+.3g" % diff), pct)
        else:
            chg = "n/a"
        rows.append((k, fmt(a), fmt(b), chg, verdict(k, a, b)))
    return rows


def compare_md(MA, MB, name_a="A", name_b="B"):
    rows = compare_rows(MA, MB)
    out = ["| metric | %s | %s | change (B-A) | verdict |" % (name_a, name_b), "|---|---:|---:|---:|---|"]
    for k, a, b, chg, v in rows:
        out.append("| %s | %s | %s | %s | %s |" % (k, a, b, chg, v))
    out.append("")
    out.append("Verdict: compares B against A; 'better' = lower for time/airtime/bytes/latency/busy%/errors, higher for "
               "link%/data%/answered/samples; changes under 2% are '~same'; blank = no known direction; "
               "n/a = not available (e.g. PERF metrics on un-instrumented firmware).")
    if not (MA.get("perf.available") and MB.get("perf.available")):
        out.append("")
        out.append("WARNING: PERF metrics are missing from %s, so CPU/latency/bytes-on-air cannot be compared."
                   % ("both runs" if not MA.get("perf.available") and not MB.get("perf.available")
                      else (name_a if not MA.get("perf.available") else name_b)))
    return "\n".join(out)


# ------------------------------------------------------------------ capture
def _link_debug():
    sys.path.insert(0, os.path.join(REPO, "tools", "link_debug"))
    import link_debug
    return link_debug


def git_ref_here():
    try:
        return subprocess.check_output(["git", "-C", REPO, "describe", "--always", "--dirty"],
                                       stderr=subprocess.DEVNULL, text=True).strip()
    except Exception:
        return None


class Board:
    """One serial board: reader thread that logs every line and survives USB re-enumeration after reboot."""

    def __init__(self, ld, path, log, stop_evt):
        self.ld, self.path, self.log, self.stop = ld, path, log, stop_evt
        self.p = None
        self.role = self.id = None
        self.csv_state = None            # True/False once "CSV output ON/OFF" seen
        self.booted_at = None
        self.lock = threading.Lock()
        self.dead = False

    def open(self, tries=1, delay=0.5):
        for _ in range(tries):
            try:
                self.p = self.ld.Port(self.path)
                return True
            except (OSError, Exception):
                time.sleep(delay)
        return False

    def send(self, cmd):
        self.log({"t": round(time.time(), 3), "port": self.path, "role": self.role, "id": self.id, "sent": cmd})
        try:
            self.p.write_line(cmd)
        except Exception:
            pass

    def pump(self):
        """Read once and log lines; reopen the port if it vanished (reboot re-enumerates native USB)."""
        try:
            lines = self.p.read_lines()
        except Exception:
            try:
                self.p.close()
            except Exception:
                pass
            self.log({"t": round(time.time(), 3), "port": self.path, "role": self.role, "id": self.id,
                      "line": "[bench] serial port dropped, reopening"})
            if not self.open(tries=40, delay=0.5):
                self.dead = True
                self.log({"t": round(time.time(), 3), "port": self.path, "role": self.role, "id": self.id,
                          "line": "[bench] board disconnected, stopped recording it"})
            return
        for line in lines:
            m = RX_ROLE.match(line)
            if m:
                self.role = m.group(1)
                self.id = int(m.group(2)) if m.group(2) else None
            m = RX_CSVMODE.match(line)
            if m:
                self.csv_state = m.group(1) == "ON"
            if line.startswith("=== XIAO"):
                self.booted_at = time.time()
            self.log({"t": round(time.time(), 3), "port": self.path, "role": self.role, "id": self.id, "line": line})

    def pump_for(self, secs, until=None):
        end = time.time() + secs
        while time.time() < end and not self.dead and not self.stop.is_set():
            self.pump()
            if until and until():
                return True
        return bool(until and until())


def fmt_mmss(sec):
    sec = max(0, int(round(sec)))
    return "%d:%02d" % (sec // 60, sec % 60)


_last_plain = [0.0]


def progress(label, t0, warmup, total, done=False, width=30):
    """One-line progress bar on a terminal (redrawn in place); a plain line every 30 s otherwise."""
    el = total if done else min(time.time() - t0, total)
    frac = el / total if total > 0 else 1.0
    fill = int(round(frac * width))
    w = int(round(warmup / total * width)) if total > 0 else 0
    bar = "".join(("=" if i < fill else (":" if i < w else "-")) for i in range(width))
    phase = "done" if done else ("warm-up" if el < warmup else "measuring")
    line = "[%s] |%s| %3d%%  %s / %s  %s left  (%s)" % (
        label, bar, int(frac * 100), fmt_mmss(el), fmt_mmss(total), fmt_mmss(total - el), phase)
    if sys.stdout.isatty():
        sys.stdout.write("\r" + line + ("\n" if done else ""))
        sys.stdout.flush()
    elif done or time.time() - _last_plain[0] >= 30:
        _last_plain[0] = time.time()
        print(line, flush=True)


def capture(args):
    ld = _link_debug()
    ports = []
    if args.hub:
        ports.append(args.hub)
    ports += list(args.nodes or [])
    if not ports:
        ports = ld.find_ports()
    if not ports:
        sys.exit("No boards found on USB. Plug them in, or pass --hub / --nodes.")
    out_dir = args.out or "."
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, time.strftime("bench_%s_%%Y%%m%%d-%%H%%M%%S.jsonl" % re.sub(r"[^\w.-]", "_", args.label)))
    f = open(out, "w")
    lock = threading.Lock()

    def log(rec):
        with lock:
            f.write(json.dumps(rec) + "\n")
            f.flush()

    stop = threading.Event()
    meta = {"label": args.label, "git_ref": args.git_ref or git_ref_here(), "ports": ports,
            "minutes": args.minutes, "warmup_s": args.warmup, "reboot": not args.no_reboot,
            "argv": sys.argv[1:], "start_time": time.time()}
    log({"t": time.time(), "meta": meta})
    boards = []
    for p in ports:
        b = Board(ld, p, log, stop)
        if b.open():
            boards.append(b)
        else:
            print("[%s] cannot open (is another program using it?)" % p)
    if not boards:
        sys.exit("No board could be opened.")
    total = args.warmup + args.minutes * 60
    print("Recording %d board(s): %.1f min measured + %d s warm-up -> %s  (Ctrl+C stops early)" %
          (len(boards), args.minutes, args.warmup, out))

    start_evt = threading.Event()
    state = {}

    def run(b):
        try:
            b.pump_for(0.5)                       # drop buffered output
            if not args.no_reboot:
                b.send("reboot")
                time.sleep(1.0)
                b.pump_for(1.0)
                if b.dead:
                    return
                b.pump_for(25, until=lambda: b.role is not None and b.booted_at and time.time() - b.booted_at > 3)
            b.send("show")
            b.pump_for(2, until=lambda: b.role is not None)
            if b.role == "HUB":
                for _ in range(2):                # make sure CSV logging ends up ON, whatever state we found
                    b.send("csv")
                    b.pump_for(2, until=lambda: b.csv_state is not None)
                    if b.csv_state:
                        break
                    b.csv_state = None
            b.send("table")
            state[b.path] = True
            # all boards synchronise on the same measurement start (warm-up is counted from here)
            while not stop.is_set() and not start_evt.is_set() and not b.dead:
                b.pump()
            end = meta_t0[0] + total
            nxt = time.time() + 60
            while time.time() < end and not stop.is_set() and not b.dead:
                b.pump()
                if time.time() >= nxt:
                    nxt += 60
                    if b.role == "HUB":
                        b.send("table")
                    elif b.role == "NODE":
                        b.send("stats")
        except Exception as e:                    # keep other boards recording
            log({"t": round(time.time(), 3), "port": b.path, "line": "[bench] capture error: %r" % (e,)})

    meta_t0 = [time.time()]
    ths = [threading.Thread(target=run, args=(b,), daemon=True) for b in boards]
    for t in ths:
        t.start()
    # measurement start = when every board finished its start sequence
    try:
        t_wait = time.time() + 90
        while len(state) < len(boards) and any(t.is_alive() for t in ths) and time.time() < t_wait:
            time.sleep(0.2)
        meta_t0[0] = time.time()
        start_evt.set()
        log({"t": time.time(), "meta": {"start_time": meta_t0[0], "roles": {b.path: b.role for b in boards}}})
        while any(t.is_alive() for t in ths):
            progress(args.label, meta_t0[0], args.warmup, total)
            for t in ths:
                t.join(timeout=1.0 / len(ths))
        progress(args.label, meta_t0[0], args.warmup, total, done=True)
    except KeyboardInterrupt:
        print("\nStopping early.")
        stop.set()
        for t in ths:
            t.join(timeout=3)
    # end sequence: final table / perf / stats, then restore state (csv off)
    final_t = time.time()
    log({"t": final_t, "meta": {"final_t": final_t}})
    for b in boards:
        if b.dead:
            continue
        try:
            if b.role == "HUB":
                b.send("table"); b.send("perf")
            elif b.role == "NODE":
                b.send("stats")
            b.pump_for(2.0)
            if b.role == "HUB" and b.csv_state:
                b.csv_state = None
                b.send("csv")
                b.pump_for(2, until=lambda b=b: b.csv_state is not None)
            b.p.close()
        except Exception:
            pass
    log({"t": time.time(), "meta": {"end_time": time.time(),
                                    "roles": {b.path: b.role for b in boards}}})
    f.close()
    print("Saved %s" % out)
    return out


# ------------------------------------------------------------------ report / compare commands
def load_metrics(path, warmup=None):
    meta, recs = load_run(path)
    if not recs:
        sys.exit("%s: no log lines found" % path)
    return compute_metrics(meta, recs, warmup)


def report_cmd(args):
    M = load_metrics(args.run, args.warmup)
    if args.json:
        print(json.dumps(M, indent=2, sort_keys=False))
    else:
        print(report_text(M))


def compare_cmd(args):
    MA, MB = load_metrics(args.a, args.warmup), load_metrics(args.b, args.warmup)
    md = compare_md(MA, MB, MA.get("run.label") or "A", MB.get("run.label") or "B")
    print(md)
    if args.md:
        with open(args.md, "w") as fh:
            fh.write(md + "\n")


# ------------------------------------------------------------------ ab
def git(*a, **kw):
    return subprocess.run(["git", "-C", REPO] + list(a), text=True, capture_output=True, **kw)


def dirty_firmware_files():
    r = git("status", "--porcelain", "--untracked-files=no", "--", "src", "lib")
    return [l for l in r.stdout.splitlines() if l.strip()]


def ab_plan(args, tmp):
    plan = []
    for name, ref in (("A", args.ref_a), ("B", args.ref_b)):
        wt = os.path.join(tmp, "wt_" + name)
        flash = [os.path.join(wt, "scripts", "flash.sh"), "-e", args.env, "--id", str(args.id)]
        plan += [("git", ["git", "-C", REPO, "worktree", "add", "--detach", wt, ref]),
                 ("flash", flash, args.node_index or "<node index>"),
                 ("wait", "%d s for boot" % args.boot_wait),
                 ("capture", "capture --label %s --git-ref %s --minutes %s --warmup %s" %
                  (name, ref, args.minutes, args.warmup)),
                 ("git", ["git", "-C", REPO, "worktree", "remove", "--force", wt])]
    plan.append(("compare", "bench.py compare <A.jsonl> <B.jsonl> --md %s" % (args.md or "-")))
    return plan


def ab_cmd(args):
    bad = dirty_firmware_files()
    if bad:
        sys.exit("Refusing to run: uncommitted changes in tracked files under src/ or lib/:\n  " + "\n  ".join(bad))
    for ref in (args.ref_a, args.ref_b):
        if git("rev-parse", "--verify", ref + "^{commit}").returncode != 0:
            sys.exit("Unknown git ref: %s" % ref)
    tmp = tempfile.mkdtemp(prefix="bench_ab_") if not args.dry_run else os.path.join(tempfile.gettempdir(), "bench_ab_XXXX")
    plan = ab_plan(args, tmp)
    print("Plan (ab, %s vs %s):" % (args.ref_a, args.ref_b))
    for step in plan:
        if step[0] in ("git",):
            print("  run:   " + " ".join(step[1]))
        elif step[0] == "flash":
            print("  run:   %s   (stdin: node board %s, then Enter to confirm)" % (" ".join(step[1]), step[2]))
        else:
            print("  %-7s%s" % (step[0] + ":", step[1]))
    if args.dry_run:
        print("(dry run: nothing executed)")
        return
    if not args.node_index:
        shutil.rmtree(tmp, ignore_errors=True)
        sys.exit("--node-index N is required (position of the NODE board in flash.sh's board list, 1-based; "
                 "flash.sh lists /dev/cu.usbmodem* sorted). Use --dry-run to preview.")
    runs = {}
    try:
        for name, ref in (("A", args.ref_a), ("B", args.ref_b)):
            wt = os.path.join(tmp, "wt_" + name)
            r = git("worktree", "add", "--detach", wt, ref)
            if r.returncode:
                sys.exit("worktree add failed: " + r.stderr)
            try:
                flash = os.path.join(wt, "scripts", "flash.sh")
                if not os.path.exists(flash):
                    sys.exit("%s has no scripts/flash.sh" % ref)
                print("\n=== %s: flashing %s ===" % (name, ref))
                rc = subprocess.run(["bash", flash, "-e", args.env, "--id", str(args.id)], cwd=wt,
                                    input="%s\n\n" % args.node_index, text=True).returncode
                if rc:
                    sys.exit("flash.sh failed for %s (exit %d)" % (ref, rc))
                print("Waiting %d s for boot..." % args.boot_wait)
                time.sleep(args.boot_wait)
                cargs = argparse.Namespace(label=name, minutes=args.minutes, hub=args.hub, nodes=args.nodes,
                                           no_reboot=False, warmup=args.warmup, out=args.out, git_ref=ref)
                runs[name] = capture(cargs)
            finally:
                git("worktree", "remove", "--force", wt)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
        git("worktree", "prune")
    compare_cmd(argparse.Namespace(a=runs["A"], b=runs["B"], md=args.md, warmup=None))


# ------------------------------------------------------------------ main
def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    c = sub.add_parser("capture", help="record serial output of the hub and nodes")
    c.add_argument("--label", required=True)
    c.add_argument("--minutes", type=float, required=True, help="measured minutes (after warm-up)")
    c.add_argument("--hub", help="hub serial port")
    c.add_argument("--nodes", nargs="*", help="node serial port(s)")
    c.add_argument("--no-reboot", action="store_true", help="do not reboot the boards at start (no boot lines, not cold)")
    c.add_argument("--warmup", type=int, default=30, help="seconds excluded from the report (default 30)")
    c.add_argument("--out", help="output directory (default .)")
    c.add_argument("--git-ref", help="firmware git ref, stored in the run metadata")
    c.set_defaults(fn=lambda a: capture(a))

    r = sub.add_parser("report", help="summarise one run")
    r.add_argument("run")
    r.add_argument("--json", action="store_true")
    r.add_argument("--warmup", type=int, help="override the warm-up stored in the file")
    r.set_defaults(fn=report_cmd)

    k = sub.add_parser("compare", help="Markdown comparison of two runs")
    k.add_argument("a"); k.add_argument("b")
    k.add_argument("--md", help="also write the table to this file")
    k.add_argument("--warmup", type=int)
    k.set_defaults(fn=compare_cmd)

    x = sub.add_parser("ab", help="flash + capture two git refs back to back, then compare")
    x.add_argument("--ref-a", required=True); x.add_argument("--ref-b", required=True)
    x.add_argument("--minutes", type=float, default=3, help="measured minutes per run (default 3)")
    x.add_argument("--warmup", type=int, default=30, help="seconds excluded from the report (default 30)")
    x.add_argument("--id", type=int, default=1, help="node ID passed to flash.sh")
    x.add_argument("--env", default="lora_star")
    x.add_argument("--node-index", type=int, help="1-based position of the NODE board in flash.sh's list")
    x.add_argument("--boot-wait", type=int, default=10)
    x.add_argument("--hub"); x.add_argument("--nodes", nargs="*")
    x.add_argument("--out"); x.add_argument("--md")
    x.add_argument("--dry-run", action="store_true")
    x.set_defaults(fn=ab_cmd)

    args = ap.parse_args(argv)
    args.fn(args)


if __name__ == "__main__":
    main()
