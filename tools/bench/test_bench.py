"""Unit tests for bench.py (no hardware). Run: python3 -m unittest discover tools/bench   or   python3 -m pytest tools/bench"""
import json, os, sys, tempfile, unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench

T0 = 1000.0
HUB = "/dev/hub"
NODE = "/dev/node"


def rec(t, line, port=HUB, role="HUB", id_=None):
    return {"t": T0 + t, "port": port, "role": role, "id": id_, "line": line}


TABLE = [" ID  seen(s)      V       A         W       C    RSSI   SNR  nodeRSSI   link    data  backlog",
         "  1      2.3  230.10    1.20     276.0   31.50  -62.0   9.5       -60  98.5%  99.1%       0",
         "  2      4.0  229.90    0.50     115.0   30.10  -80.0   4.0       -78  90.0%  80.0%       3"]


def base_records(perf=False):
    r = [
        rec(0, "=== XIAO ESP32-S3 LoRa polling network ==="),
        rec(0.1, "Role : HUB"),
        rec(0.2, "Radio: 915.0 MHz, BW 250 kHz, SF7, CR 4/5, 14 dBm"),
        rec(0.3, "Airtime: poll 20.5 ms | reply 40.1 ms (1 sample) to 150.2 ms (6 samples)"),
        rec(0.4, "Per node ~80.0 ms. Polling 50 nodes takes ~4.00 s of each 10.0 s cycle; the rest is for retries."),
        rec(0.5, "Reply timeout 190.0 ms. HUB running. Open the web page to set the clock."),
        rec(1, "CSV output ON"),
        # warm-up (meta warmup_s = 10): must be ignored
        rec(5, "[HUB] cycle 1: 0/2 answered, 9 retries, 0 backfilled, 9999 ms | missed: 1 2"),
        # measured window
        rec(20, "[HUB] cycle 2: 2/2 answered, 0 retries, 0 backfilled, 100 ms"),
        rec(30, "[HUB] cycle 3: 1/2 answered, 2 retries, 1 backfilled, 300 ms | missed: 2"),
        rec(40, "[HUB] cycle 4: 2/2 answered, 1 retries, 0 backfilled, 200 ms | RAN OUT OF TIME"),
        rec(21, "CSV,12:00:01,1,10,230.10,1.20,276.0,31.50,0,0,-62.0,9.5"),
        rec(31, "CSV,12:00:02,1,11,230.10,1.20,276.0,31.50,0,1,-64.0,8.5"),
        rec(32, "CSV,12:00:02,2,5,229.90,0.50,115.0,30.10,0,0,-80.0,4.0"),
        rec(41, "CSV,12:00:03,2,6,229.90,0.50,115.0,30.10,0,0,-82.0,2.0"),
        rec(33, "[RADIO] resetting radio (no node has answered for several cycles)"),
        rec(34, "[TX] error -5"),
        rec(35, "NOTE: last reset was a watchdog (the code hung and recovered)"),
        rec(0.6, "Hello from node", port=NODE, role="NODE", id_=1),
    ]
    r += [rec(59 + i, l) for i, l in enumerate(TABLE)]
    if perf:
        for i, (busy, n, avg) in enumerate([(3.0, 10, 400), (5.0, 30, 500)]):
            r.append(rec(22 + 10 * i, "PERF,role=hub,id=0,up_s=%d,win_ms=10000,loop_busy_pct=%s,loop_max_us=850,"
                         "heap=180000,tx_pkts=40,tx_bytes=1120,tx_air_ms=668,rx_bad=1,lat_n=%d,lat_avg_ms=%d,"
                         "lat_max_ms=%d,ooT=0,note=hello" % (30 + 10 * i, busy, n, avg, 900 + 100 * i)))
        r.append(rec(5, "PERF,role=hub,id=0,win_ms=10000,loop_busy_pct=99,tx_pkts=1000"))   # warm-up: ignored
        r.append(rec(61, "PERF,role=hub,id=0,win_ms=500,loop_busy_pct=77,tx_pkts=500"))     # after final_t: ignored
    return r


META = {"label": "X", "start_time": T0, "warmup_s": 10, "final_t": T0 + 60}


class TestParsing(unittest.TestCase):
    def test_cycle_plain(self):
        c = bench.parse_cycle("[HUB] cycle 12: 3/5 answered, 2 retries, 1 backfilled, 345 ms")
        self.assertEqual((c["cycle"], c["answered"], c["known"], c["retries"], c["backfilled"], c["ms"]),
                         (12, 3, 5, 2, 1, 345))
        self.assertEqual(c["missed"], [])
        self.assertFalse(c["out_of_time"])

    def test_cycle_missed_and_out_of_time(self):
        c = bench.parse_cycle("[HUB] cycle 7: 1/3 answered, 4 retries, 0 backfilled, 9000 ms | missed: 1 2 | RAN OUT OF TIME")
        self.assertEqual(c["missed"], [1, 2])
        self.assertTrue(c["out_of_time"])
        c = bench.parse_cycle("[HUB] cycle 8: 3/3 answered, 0 retries, 0 backfilled, 50 ms | RAN OUT OF TIME")
        self.assertEqual(c["missed"], [])
        self.assertTrue(c["out_of_time"])
        self.assertIsNone(bench.parse_cycle("[HUB] clock set from NTP"))

    def test_csv(self):
        c = bench.parse_csv_line("CSV,12:00:01,3,10,230.10,1.20,276.0,31.50,0,1,-62.0,9.5")
        self.assertEqual((c["id"], c["seq"], c["backfill"], c["rssi"], c["snr"]), (3, 10, True, -62.0, 9.5))
        self.assertIsNone(bench.parse_csv_line("CSV,time,id,seq,V,A,W,C,status,backfill,rssi,snr"))
        self.assertIsNone(bench.parse_csv_line("CSV output ON"))

    def test_table(self):
        self.assertIsNone(bench.parse_table_row(TABLE[0]))
        self.assertTrue(bench.RX_TABLE_HDR.match(TABLE[0]))
        r = bench.parse_table_row(TABLE[2])
        self.assertEqual((r["id"], r["link_pct"], r["data_pct"], r["backlog"]), (2, 90.0, 80.0, 3))

    def test_perf_parse(self):
        p = bench.parse_perf("PERF,role=hub,id=0,heap=180000,loop_busy_pct=3.2,note=abc")
        self.assertEqual(p["heap"], 180000)
        self.assertIsInstance(p["heap"], int)
        self.assertEqual(p["loop_busy_pct"], 3.2)
        self.assertEqual(p["note"], "abc")
        self.assertIsNone(bench.parse_perf("[HUB] cycle 1"))

    def test_perf_aggregate(self):
        a = bench.aggregate_perf([
            {"win_ms": 10000, "loop_busy_pct": 2.0, "tx_pkts": 10, "lat_n": 10, "lat_avg_ms": 100, "lat_max_ms": 300},
            {"win_ms": 10000, "loop_busy_pct": 4.0, "tx_pkts": 20, "lat_n": 30, "lat_avg_ms": 200, "lat_max_ms": 250}])
        self.assertEqual(a["loop_busy_pct.mean"], 3.0)
        self.assertEqual(a["loop_busy_pct.max"], 4.0)
        self.assertEqual(a["tx_pkts.sum"], 30)
        self.assertAlmostEqual(a["tx_pkts.per_min"], 90.0)
        self.assertAlmostEqual(a["lat_avg_ms.mean"], 175.0)      # weighted by lat_n
        self.assertEqual(a["lat_max_ms.max"], 300)
        self.assertEqual(a["lat_n.sum"], 40)


class TestReport(unittest.TestCase):
    def test_baseline_no_perf(self):
        M = bench.compute_metrics(META, base_records(perf=False))
        self.assertEqual(M["cycles"], 3)                       # warm-up cycle excluded
        self.assertAlmostEqual(M["cycle_ms.mean"], 200.0)
        self.assertEqual(M["cycle_ms.p50"], 200)
        self.assertEqual(M["cycle_ms.max"], 300)
        self.assertAlmostEqual(M["answered_ratio"], 5 / 6)
        self.assertAlmostEqual(M["retries_per_cycle"], 1.0)
        self.assertAlmostEqual(M["backfilled_per_cycle"], 1 / 3)
        self.assertEqual(M["out_of_time_cycles"], 1)
        self.assertEqual(M["cycles_with_missed"], 1)
        self.assertEqual(M["radio_resets"], 1)
        self.assertEqual(M["radio_error_lines"], 2)
        self.assertEqual(M["watchdog_resets"], 1)
        self.assertEqual(M["boot.poll_air_ms"], 20.5)
        self.assertEqual(M["boot.replymax_air_ms"], 150.2)
        self.assertEqual(M["boot.per_node_ms"], 80.0)
        self.assertEqual(M["boot.reply_timeout_ms"], 190.0)
        self.assertEqual(M["node1.link_pct"], 98.5)
        self.assertEqual(M["node2.data_pct"], 80.0)
        self.assertEqual(M["samples.total"], 4)
        self.assertAlmostEqual(M["backfill_fraction"], 0.25)
        self.assertAlmostEqual(M["rssi_mean_dbm"], (-62 - 64 - 80 - 82) / 4)
        self.assertAlmostEqual(M["run.measured_min"], 50 / 60.0)
        self.assertAlmostEqual(M["samples_per_min.node1"], 2 / (50 / 60.0))
        # unavailable without PERF
        self.assertFalse(M["perf.available"])
        self.assertIsNone(M["latency_avg_ms"])
        self.assertEqual(bench.fmt(M["latency_avg_ms"]), "n/a")
        txt = bench.report_text(M)
        self.assertIn("n/a", txt)
        self.assertIn("no PERF lines", txt)

    def test_with_perf(self):
        M = bench.compute_metrics(META, base_records(perf=True))
        self.assertTrue(M["perf.available"])
        self.assertEqual(M["perf.hub.windows"], 2)             # warm-up and post-final PERF ignored
        self.assertAlmostEqual(M["perf.hub.loop_busy_pct.mean"], 4.0)
        self.assertEqual(M["perf.hub.loop_busy_pct.max"], 5.0)
        self.assertEqual(M["perf.hub.tx_pkts.sum"], 80)
        self.assertAlmostEqual(M["perf.hub.tx_pkts.per_min"], 240.0)
        self.assertEqual(M["perf.hub.rx_bad.sum"], 2)
        self.assertAlmostEqual(M["latency_avg_ms"], (400 * 10 + 500 * 30) / 40)
        self.assertEqual(M["latency_max_ms"], 1000)
        self.assertNotIn("perf.hub.note.mean", M)
        self.assertNotIn("NOTE: no PERF", bench.report_text(M))

    def test_report_json_roundtrip_and_file_load(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "run.jsonl")
            with open(p, "w") as f:
                f.write(json.dumps({"t": T0, "meta": META}) + "\n")
                f.write("garbage line\n")
                for r in base_records():
                    f.write(json.dumps(r) + "\n")
            meta, recs = bench.load_run(p)
            self.assertEqual(meta["label"], "X")
            M = bench.compute_metrics(meta, recs)
            json.dumps(M)
            self.assertEqual(M["cycles"], 3)


class TestCompare(unittest.TestCase):
    def test_direction_hints(self):
        A = {"cycle_ms.mean": 200.0, "link_pct.mean": 90.0, "perf.hub.loop_busy_pct.mean": 5.0,
             "perf.hub.tx_bytes.per_min": 1000.0, "latency_avg_ms": None, "radio_resets": 0,
             "perf.hub.tx_pkts.sum": 10, "boot.tx_dbm": 14.0, "node1.data_pct": 80.0}
        B = {"cycle_ms.mean": 150.0, "link_pct.mean": 85.0, "perf.hub.loop_busy_pct.mean": 5.05,
             "perf.hub.tx_bytes.per_min": 1500.0, "latency_avg_ms": None, "radio_resets": 2,
             "perf.hub.tx_pkts.sum": 20, "boot.tx_dbm": 14.0, "node1.data_pct": 90.0}
        v = {k: bench.verdict(k, A[k], B[k]) for k in A}
        self.assertEqual(v["cycle_ms.mean"], "better")
        self.assertEqual(v["link_pct.mean"], "worse")
        self.assertEqual(v["perf.hub.loop_busy_pct.mean"], "~same")
        self.assertEqual(v["perf.hub.tx_bytes.per_min"], "worse")
        self.assertEqual(v["radio_resets"], "worse")
        self.assertEqual(v["node1.data_pct"], "better")
        self.assertEqual(v["latency_avg_ms"], "")
        self.assertEqual(v["perf.hub.tx_pkts.sum"], "")        # raw sums have no hint; per_min does
        self.assertEqual(v["boot.tx_dbm"], "")

    def test_compare_markdown(self):
        MA = bench.compute_metrics(META, base_records(perf=False))
        MB = bench.compute_metrics(dict(META, label="Y"), base_records(perf=True))
        md = bench.compare_md(MA, MB, "A", "B")
        self.assertIn("| metric | A | B | change (B-A) | verdict |", md)
        self.assertIn("| cycle_ms.mean | 200.00 | 200.00 |", md)
        self.assertIn("WARNING: PERF metrics are missing from A", md)
        self.assertTrue(any(l.startswith("| perf.hub.loop_busy_pct.mean | n/a |") for l in md.splitlines()))
        self.assertNotIn("better", [r[4] for r in bench.compare_rows(MA, MA)])


class TestAb(unittest.TestCase):
    def test_dry_run_prints_plan(self):
        import io, contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            try:
                bench.main(["ab", "--ref-a", "HEAD", "--ref-b", "HEAD", "--dry-run", "--node-index", "1"])
            except SystemExit as e:                # a dirty src/ tree must refuse, never run
                self.assertIn("uncommitted", str(e))
                return
        out = buf.getvalue()
        self.assertIn("worktree add --detach", out)
        self.assertIn("flash.sh -e lora_star --id 1", out)
        self.assertIn("dry run", out)


if __name__ == "__main__":
    unittest.main()


class HeldColumnTest(unittest.TestCase):
    def test_backfill_column_values(self):
        live = bench.parse_csv_line("CSV,T+1.000,1,5,120.00,1.00,120.0,40.00,1,0,-40.0,9.5")
        bf = bench.parse_csv_line("CSV,T+1.000,1,5,120.00,1.00,120.0,40.00,1,1,-40.0,9.5")
        held = bench.parse_csv_line("CSV,T+1.000,1,5,120.00,1.00,120.0,40.00,1,2,-40.0,9.5")
        self.assertEqual((live["backfill"], live["held"]), (False, False))
        self.assertEqual((bf["backfill"], bf["held"]), (True, False))
        self.assertEqual((held["backfill"], held["held"]), (False, True))


class SkippedSuffixTest(unittest.TestCase):
    def test_skipped_suffix(self):
        c = bench.parse_cycle("[HUB] cycle 9: 2/2 answered, 0 retries, 0 backfilled, 70 ms | missed: 3 | skipped 1")
        self.assertEqual((c["answered"], c["known"], c["missed"], c["skipped"]), (2, 2, [3], 1))
        c = bench.parse_cycle("[HUB] cycle 9: 3/3 answered, 0 retries, 0 backfilled, 70 ms")
        self.assertEqual(c["skipped"], 0)


class OptimizedTableRowTest(unittest.TestCase):
    ROW = "  1      0.4  120.10    1.00     120.1   40.00   -40.0   9.5       -41  100.0%  100.0%       0"

    def test_baseline_row(self):
        r = bench.parse_table_row(self.ROW)
        self.assertEqual((r["link_pct"], r["backlog"], r["held"], r["skipped"]), (100.0, 0, None, None))

    def test_held_and_skipped_columns(self):
        r = bench.parse_table_row(self.ROW + "      12")
        self.assertEqual((r["link_pct"], r["held"], r["skipped"]), (100.0, 12, None))
        r = bench.parse_table_row(self.ROW + "      12       5")
        self.assertEqual((r["data_pct"], r["held"], r["skipped"]), (100.0, 12, 5))
