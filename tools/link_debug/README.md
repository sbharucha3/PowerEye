# LoRa link debugger (`lora_star`)

Use this when the hub and the nodes are plugged into **different computers**. It finds out where the hub-to-node link breaks.

Each computer records its own boards. Then you copy the recordings onto one computer and it compares them.

## 1. Record, on every computer at the same time

```bash
python3 tools/link_debug/link_debug.py capture --minutes 3 --label hub-pc     # on the hub's computer
python3 tools/link_debug/link_debug.py capture --minutes 3 --label node-pc    # on the nodes' computer
```

- It finds every XIAO on USB by itself. Use `--port <port>` to pick one board.
- While it runs, it prints each poll, cycle and radio event, so you can watch.
- Close the Arduino Serial Monitor first, because only one program can use a port at a time.
- Each computer saves a file named `link_<label>_<time>.jsonl` in the current folder.
- **Optional:** press a board's **R** (reset) button during the recording. Airtime and `MAX_NODES` are only printed at boot, so this captures them too.

**What it sends to the boards:** only the firmware's own read-only commands, `show`, `stats` (nodes) and `table` (hub), plus `v` on nodes. `v` turns on one log line per poll, and the tool turns it back off when it finishes. Nothing is saved to flash.

## 2. Compare, on one computer

```bash
python3 tools/link_debug/link_debug.py report link_hub-pc_*.jsonl link_node-pc_*.jsonl
```

### What the report checks

- **Settings:** every board's frequency, bandwidth, SF, CR, TX power, cycle and sample time, side by side. Every board must be built from the **same `config.h`**. Any difference is flagged.
- **Polls, matched by cycle number:**
  - Every poll carries the hub's cycle number, so each node's "polled (cycle N)" lines are matched against the hub's "cycle N" lines.
  - This doesn't need the two computers' clocks to agree.
  - It shows the share of the hub's cycles each node actually heard, and flags a node that is being polled by a **different hub**.
- **Hub speed, from a node log alone:** the cycle numbers show how often the hub really cycles. A hub that cycles much slower than the node's `CYCLE_MS` is running a different build or config.
- **Hub's view:** the `table` (link %, data %, last heard) next to what each node says it heard. If a node hears polls but the hub's link % is low, the replies are being lost on the way back.
- **Node health:**
  - nodes with no ID;
  - IDs above `MAX_NODES`;
  - "not polled for" warnings;
  - radio resets and TX errors;
  - reboots;
  - a backlog that keeps growing (the hub is falling behind);
  - repeated large clock re-syncs, which is what two hubs polling one node looks like.

The report ends with a numbered list of findings in plain words.

## Requirements

- Python 3.8 or newer.
- macOS / Linux: nothing else to install.
- Windows: `pip install pyserial`.
