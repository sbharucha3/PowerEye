# Link debugger recordings

Drop `link_*.jsonl` files from `tools/link_debug/link_debug.py` here, then run
`python3 ../tools/link_debug/link_debug.py report` from this folder.

- `link_nodes-1-2_20261130-190844.jsonl`: nodes 1 and 2, 19:05:46 to 19:08:44 EST.
  - Node 1 heard every poll (1.13 s cycles) and sent 150 replies, but its backlog stayed at 1197, so the hub never received them.
  - Node 2 was not polled at all.
