#!/usr/bin/env python3
"""
Guided test: does phone / Wi-Fi activity on the hub break LoRa polling?

Reads the hub (and node, if plugged in) serial output, walks you through four phases and tells you on
screen what to do and when. Each phase measures for --phase-s seconds with a progress bar; the last
--heads-up-s seconds of every phase show the NEXT instruction, so nothing catches you by surprise.

  A  phone NOT on the hub's Wi-Fi                     (baseline)
  B  phone joined to the hub's Wi-Fi, page NOT open   (Wi-Fi association only)
  C  dashboard page open on the phone                 (page traffic)
  D  page closed, phone off the hub's Wi-Fi           (does it recover?)

Per phase it reports: polls answered (from the hub's "[HUB] cycle" lines), missed cycles, retries, the hub's
PERF web/heap/loop numbers and, with the node plugged in, whether the node HEARD the polls (node `stats`).
  node heard the polls but the hub missed the replies -> hub receive problem
  node did not hear the polls                         -> hub transmit problem

Usage (close every serial monitor first; boards already flashed):
  python3 tools/bench/wifi_test.py                 # auto-detects hub and node
  python3 tools/bench/wifi_test.py --hub /dev/cu.usbmodem101 --node /dev/cu.usbmodem2101 --phase-s 60
Writes wifi_test_<time>.jsonl (every line) and wifi_test_<time>.md (summary).
"""
import argparse, json, os, re, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bench  # noqa: E402  (reuses the regexes, PERF parser and serial helper)

RX_NODE_STATS = re.compile(r"polls heard (\d+) \| replies (\d+)")
RX_NODE_PREP = re.compile(r"Reply prep max ([\d.]+) ms")

PHASES = [
    ("A", "Phone OFF the hub's Wi-Fi",
     "Make sure your phone is NOT connected to the hub's Wi-Fi network (turn phone Wi-Fi off, or join another network)."),
    ("B", "Phone ON the hub's Wi-Fi, page closed",
     "Join the hub's Wi-Fi network on your phone (LoRa-Hub / lorahub123). Do NOT open the page yet."),
    ("C", "Dashboard page open",
     "Open http://192.168.4.1 on the phone and leave it open (reload it 2-3 times during this phase)."),
    ("D", "Page closed, phone off the Wi-Fi",
     "Close the page and disconnect the phone from the hub's Wi-Fi (turn phone Wi-Fi off)."),
]


def mmss(s):
    s = max(0, int(round(s)))
    return "%d:%02d" % (s // 60, s % 60)


class Reader:
    """Background reader for one board: timestamps every line, keeps them for the main thread."""

    def __init__(self, ld, path, log):
        self.path, self.log = path, log
        self.p = ld.Port(path)
        self.lines = []
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.t = threading.Thread(target=self.run, daemon=True)
        self.t.start()

    def run(self):
        while not self.stop.is_set():
            try:
                got = self.p.read_lines()
            except Exception as e:
                self.log({"t": time.time(), "port": self.path, "line": "[wifi_test] read error %r" % (e,)})
                time.sleep(0.5)
                continue
            now = time.time()
            for ln in got:
                self.log({"t": round(now, 3), "port": self.path, "line": ln})
                with self.lock:
                    self.lines.append((now, ln))

    def send(self, cmd):
        self.log({"t": round(time.time(), 3), "port": self.path, "sent": cmd})
        try:
            self.p.write_line(cmd)
        except Exception:
            pass

    def since(self, t0):
        with self.lock:
            return [(t, l) for (t, l) in self.lines if t >= t0]

    def close(self):
        self.stop.set()
        self.t.join(timeout=1)
        try:
            self.p.close()
        except Exception:
            pass


def detect_role(r, wait=4.0):
    t0 = time.time()
    r.send("show")
    while time.time() - t0 < wait:
        for _, ln in r.since(t0):
            m = bench.RX_ROLE.match(ln.strip())
            if m:
                return m.group(1)
        time.sleep(0.1)
    return None


def node_stats(r, wait=3.0):
    """(polls heard, replies, reply prep max ms or None) from the node's `stats` output, or None."""
    if r is None:
        return None
    t0 = time.time()
    r.send("stats")
    got = None
    while time.time() - t0 < wait:
        prep = None
        for _, ln in r.since(t0):
            m = RX_NODE_STATS.search(ln)
            if m:
                got = (int(m.group(1)), int(m.group(2)))
            mp = RX_NODE_PREP.search(ln)
            if mp:
                prep = float(mp.group(1))
        if got and (prep is not None or time.time() - t0 > 1.0):
            return got + (prep,)
        time.sleep(0.1)
    return got + (None,) if got else None


def cycle_stats(lines):
    n = polled = answered = retries = missed_cycles = oot = 0
    for _, ln in lines:
        m = bench.RX_CYCLE.match(ln.strip())
        if not m:
            continue
        n += 1
        answered += int(m.group(2)); polled += int(m.group(3)); retries += int(m.group(4))
        if bench.RX_MISSED.search(m.group(7)):
            missed_cycles += 1
        if "RAN OUT OF TIME" in m.group(7):
            oot += 1
    return {"cycles": n, "polled": polled, "answered": answered, "retries": retries,
            "missed_cycles": missed_cycles, "out_of_time": oot,
            "answered_pct": (100.0 * answered / polled) if polled else None}


def perf_stats(lines):
    ps = [bench.parse_perf(ln) for _, ln in lines]
    ps = [p for p in ps if p and p.get("role") == "hub"]
    if not ps:
        return {}
    def mx(k):
        v = [p[k] for p in ps if isinstance(p.get(k), (int, float))]
        return max(v) if v else None
    def mn(k):
        v = [p[k] for p in ps if isinstance(p.get(k), (int, float))]
        return min(v) if v else None
    return {"perf_lines": len(ps), "web_busy_pct_max": mx("web_busy_pct"), "web_max_us": mx("web_max_us"),
            "loop_max_us": mx("loop_max_us"), "heap_min": mn("heap_min"), "rx_bad": sum(p.get("rx_bad", 0) or 0 for p in ps)}


def bar_line(label, frac, el, total, extra, width=28):
    fill = int(round(frac * width))
    return "[%s] |%s%s| %3d%%  %s / %s  %s left  %s" % (
        label, "=" * fill, "-" * (width - fill), int(frac * 100), mmss(el), mmss(total), mmss(total - el), extra)


def draw(line):
    if sys.stdout.isatty():
        cols = 160
        try:
            cols = os.get_terminal_size().columns
        except OSError:
            pass
        sys.stdout.write("\r\033[K" + line[:cols - 1])
        sys.stdout.flush()


def instruct(code, title, text):
    print("\n" + "=" * 72)
    print(" PHASE %s: %s" % (code, title))
    print(" DO THIS: " + text)
    print("=" * 72)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hub"); ap.add_argument("--node")
    ap.add_argument("--phase-s", type=int, default=60, help="seconds measured per phase (default 60)")
    ap.add_argument("--heads-up-s", type=int, default=15, help="show the next instruction this long before a phase ends")
    ap.add_argument("--out", default=".")
    a = ap.parse_args()

    ld = bench._link_debug()
    stamp = time.strftime("%Y%m%d-%H%M%S")
    jpath = os.path.join(a.out, "wifi_test_%s.jsonl" % stamp)
    mpath = os.path.join(a.out, "wifi_test_%s.md" % stamp)
    jf = open(jpath, "w")
    jlock = threading.Lock()

    def log(rec):
        with jlock:
            jf.write(json.dumps(rec) + "\n")

    ports = [p for p in (a.hub, a.node) if p] or ld.find_ports()
    if not ports:
        sys.exit("No boards found. Plug in the hub (and node) and close any serial monitor.")
    readers = {}
    for p in ports:
        try:
            readers[p] = Reader(ld, p, log)
        except Exception as e:
            print("%s: cannot open (%s). Is a serial monitor still open?" % (p, e))
    hub = node = None
    if a.hub and a.hub in readers:
        hub = readers[a.hub]
    if a.node and a.node in readers:
        node = readers[a.node]
    for p, r in readers.items():
        if r in (hub, node):
            continue
        role = detect_role(r) or detect_role(r, wait=6.0)
        print("%s: %s" % (p, role or "no answer"))
        if role == "HUB" and hub is None:
            hub = r
        elif role == "NODE" and node is None:
            node = r
    if hub is None and node is not None and len(readers) == 2:
        hub = next(r for r in readers.values() if r is not node)
        print("%s did not answer; assuming it is the hub (the other board is the node)." % hub.path)
    if hub is None:
        sys.exit("Could not find the hub (no 'Role : HUB' answer). Close any serial monitor on it, or use --hub PORT.")
    print("Hub : %s\nNode: %s" % (hub.path, node.path if node else "not connected (node-side check skipped)"))
    hub.send("perf on")
    log({"t": time.time(), "meta": {"hub": hub.path, "node": node.path if node else None, "phase_s": a.phase_s}})

    results = []
    total_s = a.phase_s * len(PHASES)
    print("\n%d phases x %d s (about %s in total). Each phase starts when you press Enter;" %
          (len(PHASES), a.phase_s, mmss(total_s)))
    print("the next instruction appears %d s before the current phase ends." % a.heads_up_s)
    instruct(*PHASES[0])
    try:
        for i, (code, title, text) in enumerate(PHASES):
            input(" Press Enter when done (phase %s will measure for %d s)... " % (code, a.phase_s))
            ns0 = node_stats(node)
            t0 = time.time()
            nxt = PHASES[i + 1] if i + 1 < len(PHASES) else None
            warned = False
            while True:
                el = time.time() - t0
                if el >= a.phase_s:
                    break
                cs = cycle_stats(hub.since(t0))
                live = "answered %d/%d%s" % (cs["answered"], cs["polled"],
                                            (" (%.0f%%)" % cs["answered_pct"]) if cs["answered_pct"] is not None else "")
                if nxt and a.phase_s - el <= a.heads_up_s:
                    if not warned:
                        warned = True
                        if sys.stdout.isatty():
                            sys.stdout.write("\r\033[K")
                        print("\n  >>> GET READY: next is phase %s (%s) in %s: %s" %
                              (nxt[0], nxt[1], mmss(a.phase_s - el), nxt[2]))
                    live += "  | next: %s in %s" % (nxt[0], mmss(a.phase_s - el))
                draw(bar_line(code, el / a.phase_s, el, a.phase_s, live))
                time.sleep(0.5)
            t1 = time.time()
            hub.send("perf")
            time.sleep(1.5)
            ns1 = node_stats(node)
            res = {"phase": code, "title": title}
            res.update(cycle_stats([x for x in hub.since(t0) if x[0] <= t1]))
            res.update(perf_stats(hub.since(t0)))
            if ns0 and ns1:
                res["node_heard"] = ns1[0] - ns0[0]
                res["node_replied"] = ns1[1] - ns0[1]
                res["node_prep_ms"] = ns1[2]
            results.append(res)
            draw(bar_line(code, 1.0, a.phase_s, a.phase_s, "done: answered %s/%s" % (res["answered"], res["polled"])))
            print()
            log({"t": time.time(), "result": res})
            if nxt:
                instruct(*nxt)
    except KeyboardInterrupt:
        print("\nStopped early.")
    finally:
        for r in readers.values():
            r.close()
        jf.close()

    # ---- summary
    def f(v, fmt="%s"):
        return "n/a" if v is None else (fmt % v)
    hdr = "| phase | what | answered | missed cycles | retries | node heard / replied | node prep max ms | web busy % | web max ms | loop max ms | heap min |"
    rows = [hdr, "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in results:
        rows.append("| %s | %s | %s/%s (%s) | %s | %s | %s | %s | %s | %s | %s | %s |" % (
            r["phase"], r["title"], r["answered"], r["polled"], f(r["answered_pct"], "%.0f%%"), r["missed_cycles"],
            r["retries"],
            ("%s / %s" % (r["node_heard"], r["node_replied"])) if "node_heard" in r else "n/a",
            f(r.get("node_prep_ms"), "%.1f"),
            f(r.get("web_busy_pct_max"), "%.0f"), f(r.get("web_max_us") and r["web_max_us"] / 1000.0, "%.0f"),
            f(r.get("loop_max_us") and r["loop_max_us"] / 1000.0, "%.0f"), f(r.get("heap_min"))))
    verdict = []
    base = next((r for r in results if r["phase"] == "A"), None)
    for r in results:
        if base and r is not base and base["answered_pct"] is not None and r["answered_pct"] is not None:
            drop = base["answered_pct"] - r["answered_pct"]
            if drop > 5:
                why = ""
                if "node_heard" in r and r["polled"]:
                    if r["node_heard"] >= 0.9 * r["polled"]:
                        why = " The node heard the polls and replied, so the HUB is missing replies (receive side)."
                    else:
                        why = " The node did not hear many polls, so the HUB's transmissions are failing."
                verdict.append("Phase %s answers %.0f points less than the baseline.%s" % (r["phase"], drop, why))
    if not verdict and results:
        verdict.append("No phase lost more than 5 points of answered polls against the baseline.")
    text = "\n".join(rows) + "\n\n" + "\n".join("- " + v for v in verdict) + "\n"
    with open(mpath, "w") as mf:
        mf.write("# Wi-Fi interference test %s\n\n" % stamp + text)
    print("\n" + text)
    print("Saved %s and %s" % (mpath, jpath))


if __name__ == "__main__":
    main()
