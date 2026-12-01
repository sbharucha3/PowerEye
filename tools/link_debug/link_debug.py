#!/usr/bin/env python3
"""LoRa link debugger for src/lora_star: works when the hub and the nodes are plugged into different computers.

QUICK START (send this to whoever has the hub or the nodes):
    python3 tools/link_debug/link_debug.py
It records the boards on that computer for 3 minutes, then says what to do with the file.

Details: each computer records its own boards, then one computer compares the recordings:

  1. On every computer, at the same time (hub computer and node computer(s)):
         python3 tools/link_debug/link_debug.py capture --minutes 3
     It finds the boards on USB, reads each board's settings, turns on per-poll logging on nodes,
     asks the hub for its node table every 10 s, and writes everything to a .jsonl file.

  2. Copy the .jsonl files onto one computer and run:
         python3 tools/link_debug/link_debug.py report link_*.jsonl

The report:
  - compares every board's radio/timing settings (all boards must be built from the same config.h);
  - matches each node's "polled (cycle N)" lines against the hub's "cycle N" lines. Cycle numbers come from
    the hub, so this needs no clock agreement between the computers, and it shows whether a node is being
    polled by a different hub;
  - shows, per node, polls heard vs hub cycles, gaps, radio resets, and what the hub's table says.

Needs Python 3.8+. On macOS/Linux it runs with no extra packages; on Windows install pyserial
(pip install pyserial). Capture only sends the firmware's own read-only commands (show, stats, table) plus
"v" on nodes to switch per-poll logging on, and switches it back off when it finishes.
"""
import argparse, glob, json, os, re, secrets, sys, threading, time

# ------------------------------------------------------------------ serial access
try:
    import serial                      # pyserial, if installed (required on Windows)
    from serial.tools import list_ports
except ImportError:
    serial = None


def find_ports():
    if serial is not None:
        ports = [p.device for p in list_ports.comports() if (p.vid == 0x303A)]   # Espressif USB
        if ports:
            return ports
    pats = ["/dev/cu.usbmodem*", "/dev/ttyACM*"]
    return sorted(p for pat in pats for p in glob.glob(pat))


class Port:
    """Minimal line-based serial port. The ESP32-S3 USB port only sends while DTR is set, and must not see
    RTS set without DTR (that resets the chip), so DTR/RTS are set before the port opens."""

    def __init__(self, path):
        self.path = path
        if serial is not None:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = path, 115200, 0.2
            s.dtr, s.rts = True, False
            s.open()
            self.s, self.fd = s, None
        else:
            import termios, fcntl, struct
            fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            a = termios.tcgetattr(fd)
            a[0] = 0; a[1] = 0; a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL; a[3] = 0
            a[4] = a[5] = termios.B115200
            termios.tcsetattr(fd, termios.TCSANOW, a)
            TIOCMBIS = getattr(termios, "TIOCMBIS", 0x8004746C)
            TIOCMBIC = getattr(termios, "TIOCMBIC", 0x8004746B)
            fcntl.ioctl(fd, TIOCMBIS, struct.pack("I", getattr(termios, "TIOCM_DTR", 0x002)))
            fcntl.ioctl(fd, TIOCMBIC, struct.pack("I", getattr(termios, "TIOCM_RTS", 0x004)))
            self.s, self.fd = None, fd
        self.buf = b""

    def write_line(self, text):
        data = (text + "\n").encode()
        if self.s is not None:
            self.s.write(data)
        else:
            os.write(self.fd, data)

    def read_lines(self):
        if self.s is not None:
            chunk = self.s.read(4096)
        else:
            import select
            r, _, _ = select.select([self.fd], [], [], 0.2)
            chunk = b""
            if r:
                try:
                    chunk = os.read(self.fd, 4096)
                except BlockingIOError:
                    pass
        self.buf += chunk
        out = []
        while b"\n" in self.buf:
            line, self.buf = self.buf.split(b"\n", 1)
            out.append(line.decode(errors="replace").rstrip("\r"))
        return out

    def close(self):
        if self.s is not None:
            self.s.close()
        else:
            os.close(self.fd)


# ------------------------------------------------------------------ parsing (shared by capture and report)
RX = {
    "boot":      re.compile(r"^=== XIAO ESP32-S3 LoRa polling network ==="),
    "reset":     re.compile(r"^NOTE: last reset was a (.+)"),
    "role":      re.compile(r"^Role : (HUB|NODE)(?:\s+ID: (\d+))?"),
    "radio":     re.compile(r"^Radio: ([\d.]+) MHz, BW (\d+) kHz, SF(\d+), CR 4/(\d+), (-?\d+) dBm"),
    "poll_cfg":  re.compile(r"^Poll : every (\d+) ms, up to (\d+) tries"),
    "data_cfg":  re.compile(r"^Data : sampled every (\d+) ms"),
    "airtime":   re.compile(r"^Airtime: poll ([\d.]+) ms \| reply ([\d.]+) ms \(1 sample\) to ([\d.]+) ms \((\d+) samples\)"),
    "nodes_cfg": re.compile(r"^Per node ~([\d.]+) ms\. Polling (\d+) nodes"),
    "radio_err": re.compile(r"^\[(RADIO|TX)\] (.+)"),
    "hub_cycle": re.compile(r"^\[HUB\] cycle (\d+): (\d+)/(\d+) answered, (\d+) retries, (\d+) backfilled, (\d+) ms"),
    "hub_row":   re.compile(r"^\s*(\d+)\s+([\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)"
                            r"\s+(-?\d+)\s+([\d.]+)%\s+([\d.]+)%\s+(\d+)(?:\s+\d+){0,2}\s*$"),   # optional trailing "held" and "skipped" columns
    "hub_none":  re.compile(r"^\s*\(no nodes heard yet\)"),
    "polled":    re.compile(r"^\[N(\d+)\] polled \(cycle (\d+)\) RSSI (-?\d+) dBm SNR (-?[\d.]+) \| sent (\d+) sample"),
    "not_polled": re.compile(r"^\[N(\d+)\] not polled for (\d+) s"),
    "sync":      re.compile(r"^\[N(\d+)\] clock synced to hub \(adjusted (-?\d+) ms\)"),
    "node_stats": re.compile(r"^Node (\d+) \| clock (synced|NOT synced) \| polls heard (\d+) \| replies (\d+) \| "
                             r"samples sent (\d+) \((\d+) backfill\) \| backlog (\d+)"),
    "verbose":   re.compile(r"^Verbose (ON|OFF)"),
    "no_id":     re.compile(r"^This node has no ID yet"),
}

PRIORITY_HINT = (" With priority polling (firmware POLL_HEALTHY_EVERY > 1) a healthy node is only polled every Nth "
                 "cycle, so a lower share is expected; compare with the 'skipped' column of the hub table.")

CONFIG_FIELDS = {
    "radio":     ["freq_mhz", "bw_khz", "sf", "cr", "tx_dbm"],
    "poll_cfg":  ["cycle_ms", "max_tries"],
    "data_cfg":  ["sample_ms"],
    "airtime":   ["poll_air_ms", "reply1_air_ms", "replymax_air_ms", "max_per_reply"],
    "nodes_cfg": ["per_node_ms", "max_nodes"],
}


def parse(line):
    for kind, rx in RX.items():
        m = rx.search(line)
        if m:
            return kind, m.groups()
    return None, None


# ------------------------------------------------------------------ capture
def capture_cmd(args):
    out, _ = capture(args)
    print(f"Saved {out}. Run the same on the other computer, then: link_debug.py report <all .jsonl files>")


def capture(args):
    ports = args.port or find_ports()
    if not ports:
        sys.exit("No boards found on USB. Plug them in, or pass --port.")
    label = args.label or ("pc-" + secrets.token_hex(2))
    out = args.out or time.strftime(f"link_{label}_%Y%m%d-%H%M%S.jsonl")
    end = time.time() + args.minutes * 60
    lock = threading.Lock()
    f = open(out, "w")

    def log(rec):
        with lock:
            f.write(json.dumps(rec) + "\n")
            f.flush()

    roles = {}

    def run(path):
        try:
            p = Port(path)
        except OSError as e:
            print(f"[{path}] cannot open: {e}")
            return
        role, verbose, turned_on = None, None, False
        t_drain = time.time() + 0.5                 # drop output buffered before we started (it has no real time)
        while time.time() < t_drain:
            p.read_lines()
        next_show, next_poll = time.time(), time.time() + 1.5
        while time.time() < end:
            now = time.time()
            if now >= next_show:
                p.write_line("show"); next_show = now + 60
            if now >= next_poll:
                if role == "HUB":
                    p.write_line("table")
                elif role == "NODE":
                    p.write_line("stats")
                    if verbose is None:
                        p.write_line("v")              # answers "Verbose ON/OFF"; fixed up below
                next_poll = now + 10
            try:
                lines = p.read_lines()
            except OSError:
                log({"t": round(time.time(), 3), "label": label, "port": path, "kind": "unplugged",
                     "line": "[link_debug] board disconnected"})
                print(f"{time.strftime('%H:%M:%S')} [{os.path.basename(path)}] board disconnected, stopped recording it")
                return
            for line in lines:
                t = time.time()
                kind, g = parse(line)
                log({"t": round(t, 3), "label": label, "port": path, "kind": kind, "line": line})
                if kind == "role":
                    role = g[0]
                    roles[path] = (g[0], g[1])
                elif kind == "verbose":
                    if verbose is None:
                        turned_on = g[0] == "ON"
                        verbose = True
                        if g[0] == "OFF":              # it was on before we toggled: put it back on
                            p.write_line("v")
                if kind in ("role", "hub_cycle", "polled", "not_polled", "radio_err", "reset", "node_stats", "no_id"):
                    print(f"{time.strftime('%H:%M:%S')} [{os.path.basename(path)}] {line.strip()}")
        if turned_on:
            p.write_line("v")                           # leave per-poll logging as we found it
            time.sleep(0.3)
        p.close()

    print(f"Recording {len(ports)} board(s) for {args.minutes} min into {out}  (Ctrl+C stops early)")
    threads = [threading.Thread(target=run, args=(pp,), daemon=True) for pp in ports]
    for th in threads:
        th.start()
    try:
        for th in threads:
            th.join()
    except KeyboardInterrupt:
        print("\nStopping early (nodes may be left with per-poll logging on; type 'v' to toggle).")
    f.close()
    return out, roles


# ------------------------------------------------------------------ report
class Device:
    def __init__(self, key):
        self.key, self.role, self.node_id = key, None, None
        self.config, self.boots, self.resets, self.radio_errs = {}, 0, [], []
        self.cycles = []        # hub: (t, cycle, answered, known, retries, ms)
        self.priority = False   # hub: priority polling seen (cycle lines end with '| skipped N')
        self.table = {}         # hub: id -> latest row dict
        self.polled = []        # node: (t, cycle, rssi, snr)
        self.not_polled_max = 0
        self.syncs = []
        self.stats = []         # node: (t, synced, heard, replies, backlog)
        self.no_id = False
        self.t0 = self.t1 = None


def load(paths):
    devs = {}
    for path in paths:
        with open(path) as fh:
            for raw in fh:
                try:
                    r = json.loads(raw)
                except json.JSONDecodeError:
                    continue
                key = f"{r['label']}:{os.path.basename(r['port'])}"
                d = devs.setdefault(key, Device(key))
                t = r["t"]
                d.t0 = t if d.t0 is None else min(d.t0, t)
                d.t1 = t if d.t1 is None else max(d.t1, t)
                kind, g = parse(r["line"])
                if kind is None:
                    continue
                if kind == "boot":
                    d.boots += 1
                elif kind == "reset":
                    d.resets.append(g[0])
                elif kind == "role":
                    d.role = g[0]
                    if g[1] is not None:
                        d.node_id = int(g[1])
                elif kind in CONFIG_FIELDS:
                    for name, val in zip(CONFIG_FIELDS[kind], g):
                        d.config[name] = val
                elif kind == "radio_err":
                    d.radio_errs.append(f"[{g[0]}] {g[1]}")
                elif kind == "hub_cycle":
                    d.role = d.role or "HUB"
                    d.cycles.append((t, int(g[0]), int(g[1]), int(g[2]), int(g[3]), int(g[5])))
                    if "| skipped " in r["line"]:
                        d.priority = True
                elif kind == "hub_row":
                    d.table[int(g[0])] = dict(seen_s=float(g[1]), V=float(g[2]), A=float(g[3]), rssi=float(g[6]),
                                              snr=float(g[7]), node_rssi=int(g[8]), link=float(g[9]),
                                              data=float(g[10]), backlog=int(g[11]), t=t)
                elif kind == "polled":
                    d.role, d.node_id = d.role or "NODE", int(g[0])
                    d.polled.append((t, int(g[1]), int(g[2]), float(g[3])))
                elif kind == "not_polled":
                    d.node_id = int(g[0])
                    d.not_polled_max = max(d.not_polled_max, int(g[1]))
                elif kind == "sync":
                    d.syncs.append((t, int(g[1])))
                elif kind == "node_stats":
                    d.role, d.node_id = d.role or "NODE", int(g[0])
                    d.stats.append((t, g[1] == "synced", int(g[2]), int(g[3]), int(g[6])))
                elif kind == "no_id":
                    d.no_id = True
    return devs


def report(args):
    files = args.files or sorted(glob.glob("link_*.jsonl"))
    if not files:
        sys.exit("No link_*.jsonl recordings in this folder. Run the tool on each computer first.")
    print("Comparing: " + ", ".join(os.path.basename(x) for x in files))
    devs = load(files)
    hubs = [d for d in devs.values() if d.role == "HUB"]
    nodes = [d for d in devs.values() if d.role == "NODE"]
    other = [d for d in devs.values() if d.role is None]
    problems = []
    say = print

    say("=" * 78)
    say("LoRa link report")
    say("=" * 78)
    say(f"Boards: {len(hubs)} hub(s), {len(nodes)} node(s)" + (f", {len(other)} unknown (no 'show' output seen)" if other else ""))
    if not hubs:
        problems.append("No hub recording. Run 'capture' on the hub's computer at the same time as the nodes.")
    if len(hubs) > 1:
        problems.append(f"{len(hubs)} boards are set as HUB. Only one hub may run on a network: set the others to "
                        "'role node' or switch them off.")

    # ---- settings
    say("\n-- Settings (every board must be flashed from the same config.h) --")
    rows = [d for d in hubs + nodes if d.config]
    names = [n for fields in CONFIG_FIELDS.values() for n in fields if any(n in d.config for d in rows)]
    if rows:
        tags = {d.key: f"{d.role or '?'}{(' N' + str(d.node_id)) if d.role == 'NODE' else ''}  {d.key}" for d in rows}
        w = max(len(t) for t in tags.values()) + 2
        say("  " + "board".ljust(w) + "".join(n.rjust(max(len(n), 6) + 2) for n in names))
        for d in rows:
            say("  " + tags[d.key].ljust(w) + "".join(str(d.config.get(n, "-")).rjust(max(len(n), 6) + 2) for n in names))
        say("  (airtime and max_nodes are only printed when a board boots; press its R button during capture to get them)")
        for n in names:
            vals = {d.config[n] for d in rows if n in d.config}
            if len(vals) > 1:
                problems.append(f"Settings differ between boards: {n} = {', '.join(sorted(vals))}. Reflash every "
                                "board (hub included) from the same commit.")
    missing = [d.key for d in hubs + nodes if not d.config]
    if missing:
        say("  No settings captured for: " + ", ".join(missing) + " (they never answered 'show').")

    # ---- hub
    hub_cycles = set()
    # Priority polling (cycle lines end with '| skipped N'): healthy nodes are polled every POLL_HEALTHY_EVERY
    # (default 2) cycles, so hearing ~50% of the hub's cycles is normal. Only flag clearly worse than that.
    priority = any(getattr(h, "priority", False) for h in devs.values())
    heard_min = 40 if priority else 80
    hub_rate = None
    max_nodes = None
    for h in hubs:
        say(f"\n-- Hub {h.key} --")
        if h.config.get("max_nodes"):
            max_nodes = int(h.config["max_nodes"])
        if h.cycles:
            c0, c1 = h.cycles[0], h.cycles[-1]
            span = max(c1[0] - c0[0], 1e-6)
            hub_rate = (c1[1] - c0[1]) / span if c1[1] > c0[1] else None
            hub_cycles |= {c[1] for c in h.cycles}
            zero = sum(1 for c in h.cycles if c[3] > 0 and c[2] == 0)
            say(f"  cycles {c0[1]}..{c1[1]} over {span:.0f} s"
                + (f" = {hub_rate:.2f} cycles/s" if hub_rate else "")
                + (f" (set to every {h.config['cycle_ms']} ms)" if "cycle_ms" in h.config else ""))
            say(f"  last cycle: {c1[2]}/{c1[3]} known nodes answered, {c1[4]} retries, took {c1[5]} ms")
            if zero:
                say(f"  {zero} cycle(s) where no known node answered")
            if c1[3] == 0:
                problems.append("The hub knows no nodes: it has never heard a reply. Check that the nodes have IDs, "
                                "the same settings, and antennas.")
        else:
            say("  no '[HUB] cycle' lines recorded")
        if h.table:
            say("  hub table (latest):  ID  seen(s)   link    data  RSSI   SNR  backlog")
            for i, r in sorted(h.table.items()):
                say(f"                      {i:3d} {r['seen_s']:7.1f} {r['link']:6.1f}% {r['data']:6.1f}% {r['rssi']:5.0f} "
                    f"{r['snr']:5.1f} {r['backlog']:7d}")
        for e in h.radio_errs:
            say(f"  radio: {e}")
        if h.resets:
            say(f"  reset reasons seen: {', '.join(h.resets)}")

    # ---- nodes
    for n in sorted(nodes, key=lambda d: d.node_id or 0):
        nid = n.node_id
        say(f"\n-- Node {nid} ({n.key}) --")
        if n.no_id or nid == 0:
            problems.append(f"{n.key}: node has no ID. Type 'id <n>' on it.")
        if max_nodes and nid and nid > max_nodes:
            problems.append(f"Node {nid}: ID is above the hub's MAX_NODES ({max_nodes}), so the hub never polls it.")
        span = (n.t1 - n.t0) if n.t0 is not None else 0
        heard = [p for p in n.polled]
        say(f"  recorded {span:.0f} s, heard {len(heard)} poll(s)"
            + (f" = {len(heard) / span:.2f}/s" if span > 0 else ""))
        if n.stats:
            s0, s1 = n.stats[0], n.stats[-1]
            say(f"  firmware counters: polls heard {s0[2]} -> {s1[2]}, replies {s0[3]} -> {s1[3]}, "
                f"backlog {s0[4]} -> {s1[4]}, clock {'synced' if s1[1] else 'NOT synced'}")
            if s1[4] > s0[4] + 5:
                problems.append(f"Node {nid}: backlog grew from {s0[4]} to {s1[4]}: the hub is falling behind on this node.")
            elif s1[3] - s0[3] >= 10 and s1[4] > 0 and s1[4] >= s0[4]:
                problems.append(f"Node {nid}: sent {s1[3] - s0[3]} replies but its backlog never went down ({s0[4]} -> "
                                f"{s1[4]}). The hub is NOT receiving its replies (polls reach the node, replies don't "
                                "reach the hub). Check that the hub runs the same build/config.h as the nodes, and the "
                                "hub's antenna and radio.")
        if heard:
            gaps = [b[0] - a[0] for a, b in zip(heard, heard[1:])]
            if gaps:
                say(f"  time between polls heard: median {sorted(gaps)[len(gaps) // 2]:.1f} s, longest {max(gaps):.1f} s")
            say(f"  signal from hub: RSSI {min(p[2] for p in heard)}..{max(p[2] for p in heard)} dBm, "
                f"SNR {min(p[3] for p in heard):.1f}..{max(p[3] for p in heard):.1f} dB")
            cyc = [p[1] for p in heard]
            if len(heard) >= 3 and heard[-1][1] > heard[0][1]:
                period = (heard[-1][0] - heard[0][0]) / (heard[-1][1] - heard[0][1])
                rng = heard[-1][1] - heard[0][1] + 1
                pct_n = 100.0 * len(set(cyc)) / rng
                say(f"  from the cycle numbers in its polls: hub cycles every {period:.2f} s; "
                    f"this node heard {len(set(cyc))} of {rng} cycles ({pct_n:.0f}%)")
                want = n.config.get("cycle_ms")
                if want and period > 1.5 * int(want) / 1000:
                    problems.append(f"Node {nid}: the hub cycles every {period:.1f} s but this node's firmware is set to "
                                    f"{int(want) / 1000:.1f} s. The hub is probably running a different build or config.h.")
                if pct_n < heard_min:
                    problems.append(f"Node {nid}: missed {100 - pct_n:.0f}% of the hub's cycles (polls lost on the air, "
                                    "or the hub skipping it)." + PRIORITY_HINT)
            overlap = any(h.t0 is not None and n.t0 is not None and h.t0 - 120 <= n.t1 and n.t0 <= h.t1 + 120
                          for h in hubs)                       # 2 min allowance for computer clock differences
            if hub_cycles and not overlap:
                problems.append(f"Node {nid}: its recording and the hub's don't overlap in time, so polls can't be "
                                "matched. Record the hub and the nodes at the same time.")
            if hub_cycles and overlap:
                lo, hi = min(hub_cycles), max(hub_cycles)
                inside = [c for c in cyc if lo - 2 <= c <= hi + 2]
                if not inside:
                    problems.append(f"Node {nid}: its polls carry hub cycle numbers {min(cyc)}..{max(cyc)}, but the "
                                    f"recorded hub was at cycles {lo}..{hi}. This node is being polled by a DIFFERENT hub.")
                else:
                    window = [c for c in hub_cycles if min(inside) <= c <= max(inside)]
                    got = len(set(inside))
                    exp = max(len(window), max(inside) - min(inside) + 1)
                    pct = 100.0 * got / exp if exp else 0
                    say(f"  heard {got} of {exp} hub cycles while both were recorded ({pct:.0f}%)")
                    if pct < heard_min:
                        problems.append(f"Node {nid}: heard only {pct:.0f}% of the hub's cycles. Either the hub isn't "
                                        "polling it every cycle (see the hub table) or polls are lost on the air."
                                        + PRIORITY_HINT)
        else:
            if n.not_polled_max:
                say(f"  firmware says: not polled for up to {n.not_polled_max} s")
            if hubs and any(h.cycles for h in hubs):
                in_table = any(nid in h.table for h in hubs)
                problems.append(f"Node {nid}: heard NO polls while the hub was running. "
                                + ("The hub table lists it, so the hub heard it before: check this node's antenna and "
                                   "radio (see radio lines)." if in_table else
                                   "The hub has never heard it either: check that both use the same settings "
                                   "(above), the ID is in range, and the antennas are on."))
            else:
                problems.append(f"Node {nid}: heard no polls.")
        if n.syncs:
            big = [s for s in n.syncs if abs(s[1]) > 50]
            if len(big) > 1:
                problems.append(f"Node {nid}: clock re-synced {len(big)} times by more than 50 ms "
                                f"({', '.join(str(s[1]) for s in big[:6])} ms). Two hubs with different clocks "
                                "polling the same node look like this.")
        for e in n.radio_errs:
            say(f"  radio: {e}")
        if n.resets:
            say(f"  reset reasons seen: {', '.join(n.resets)}")
        if n.boots > 1:
            problems.append(f"Node {nid}: rebooted {n.boots - 1} time(s) during the recording.")
        for h in hubs:
            if nid in h.table:
                r = h.table[nid]
                say(f"  hub's view: link {r['link']:.1f}%, data {r['data']:.1f}%, last heard {r['seen_s']:.1f} s ago, "
                    f"hub RSSI {r['rssi']:.0f} dBm")
                if heard and r["link"] < 80:
                    problems.append(f"Node {nid}: it hears polls but the hub only counts {r['link']:.0f}% link: "
                                    "replies are being lost on the way back to the hub.")
            elif h.table or h.cycles:
                say("  hub's view: NOT in the hub's table (the hub has never heard a reply from it)")

    say("\n" + "=" * 78)
    if problems:
        say("Findings:")
        for i, p in enumerate(problems, 1):
            say(f"  {i}. {p}")
    else:
        say("No problems found in this recording.")
    say("=" * 78)



def guided():
    print("""
LoRa link debugger
------------------
This records the hub or node boards plugged into THIS computer for 3 minutes, so they can be compared with
the boards on the other computer. It only reads from the boards; it doesn't change their settings.
  - Close the Arduino Serial Monitor first (only one program can use a board's port at a time).
  - Keep the hub and the nodes powered and running for the whole 3 minutes.
  - Best: start this at the same time on the hub's computer and on the nodes' computer.
""")
    ports = find_ports()
    if not ports:
        sys.exit("No boards found on USB. Plug the board(s) in and run this again."
                 + (" On Windows, first run: pip install pyserial" if serial is None and os.name == "nt" else ""))
    print(f"Found {len(ports)} board(s): {', '.join(ports)}\n")
    a = argparse.Namespace(port=ports, minutes=float(os.environ.get("LINK_DEBUG_MINUTES", "3")), label="tmp", out=time.strftime("link_tmp_%Y%m%d-%H%M%S.jsonl"))
    out, roles = capture(a)
    hubs = [r for r in roles.values() if r[0] == "HUB"]
    nodes = sorted(int(r[1]) for r in roles.values() if r[0] == "NODE" and r[1])
    tag = "hub" if hubs else ("nodes-" + "-".join(map(str, nodes)) if nodes else "unknown")
    final = time.strftime(f"link_{tag}_%Y%m%d-%H%M%S.jsonl")
    with open(out) as fh:
        recs = [json.loads(x) for x in fh if x.strip()]
    with open(final, "w") as fh:                      # name the recording after its boards
        for r in recs:
            r["label"] = tag
            fh.write(json.dumps(r) + "\n")
    os.remove(out)
    found = (["HUB"] if hubs else []) + ([f"node(s) {', '.join(map(str, nodes))}"] if nodes else [])
    print(f"\nDone. Recorded: {' + '.join(found) or 'boards that never answered (are they running lora_star?)'}")
    print(f"Saved: {os.path.abspath(final)}")
    others = [x for x in glob.glob("link_*.jsonl") if x != final and time.time() - os.path.getmtime(x) < 3600]
    if others:
        print("\nOther recordings from the last hour are in this folder, so comparing now:\n")
        report(argparse.Namespace(files=[final] + sorted(others)))
    else:
        print("""
NEXT STEP
  Send the file above to the person debugging (Slack, email, Drive).
  They put it in one folder with the other computer's file and run:
      python3 tools/link_debug/link_debug.py report
""")

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd")
    c = sub.add_parser("capture", help="record the boards on this computer")
    c.add_argument("--minutes", type=float, default=3.0, help="how long to record (default 3)")
    c.add_argument("--port", action="append", help="serial port to use (repeatable; default: auto-detect)")
    c.add_argument("--label", help="name for this computer in the report, e.g. hub-pc (default: random)")
    c.add_argument("--out", help="output file (default: link_<label>_<time>.jsonl)")
    r = sub.add_parser("report", help="compare recordings from one or more computers")
    r.add_argument("files", nargs="*", help=".jsonl files from 'capture' (default: every link_*.jsonl here)")
    a = ap.parse_args()
    if a.cmd is None:
        guided()
    elif a.cmd == "capture":
        capture_cmd(a)
    else:
        report(a)


if __name__ == "__main__":
    main()
