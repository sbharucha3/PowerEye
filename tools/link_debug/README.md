# LoRa link debugger (`lora_star`)

## Current troubleshooting: capture the node boards

The hub-side capture found that the hub cycles at 1 Hz but received no replies
from its two known nodes during the 3-minute recording. The node boards need to
be captured over USB to determine whether they hear the hub's polls.

On the computer the node boards are connected to:

1. Keep the hub and nodes powered, and connect the node board(s) to this
   computer by USB.
2. Close Arduino Serial Monitor or any other program using their serial ports.
3. From the repository root, run:

   ```bash
   python3 tools/link_debug/link_debug.py
   ```

4. Let it finish the full 3-minute capture. It detects the boards, briefly
   enables per-poll logging, and restores the previous logging setting when
   finished. Don't reset or reconfigure the boards during capture.
5. Send the generated `link_nodes-<IDs>_....jsonl` file to the person
   debugging, or copy it into the hub computer's repository.

For a cycle-by-cycle comparison, capture on the hub computer at the same time
as on the node computer. Tell the person debugging when the nodes are connected
and ready so they can start the hub capture.

## Quick start: one command per computer

Run this on the computer the **hub** is plugged into, and on the computer the **nodes** are plugged into, at the same time:

```bash
python3 tools/link_debug/link_debug.py
```

It records for 3 minutes and saves a file named after the boards it found, such as `link_hub_….jsonl` or `link_nodes-1-2_….jsonl`. Then it prints what to do next. If the other computer's file is already in the same folder, it compares the two straight away.

### For AI assistants (Copilot, Claude, etc.)

If a teammate asked you to "run the link debugger", do this:

1. From the repo root, run `python3 tools/link_debug/link_debug.py`. On Windows, run `pip install pyserial` first if `import serial` fails.
   - It needs **no input** and runs for about **3 minutes**, so allow at least 4 minutes before timing out.
   - Don't set role or ID on the boards, and don't send other commands. The tool only reads.
2. If it says **"No boards found"**, ask the user to plug the board in and close the Arduino Serial Monitor (or any other serial monitor), then run it again.
3. When it finishes, tell the user:
   - the **full path of the saved `link_….jsonl` file**, and that it needs to go to the person debugging (Slack, email or Drive);
   - which boards it recorded, from the line starting with `Done. Recorded:`;
   - the **Findings** list, if it printed a report.
4. To compare files the user has collected, put them in one folder and run `python3 tools/link_debug/link_debug.py report` from that folder.

---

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
