#pragma once
#include <stdint.h>
#include "config.h"
#include "sample.h"
#include "seqtrack.h"

// ---------- Packet types ----------
// Wire format v2 (see codec.h). Old v1 firmware used 0xA1 / 0xD2; the new type bytes make
// old and new firmware ignore each other's packets instead of misparsing them.
// PKT_REPLY2_HOLD = a reply that also carries a hold run (see hold.h): same header plus one holdLen byte.
// Reply types 0xD5/0xD6 carry 15-byte samples (with frequency and THD). The earlier 9-byte layout used
// 0xD3/0xD4; a hub rejects those, so a node on old firmware shows up as not answering instead of misparsing.
// KEY: do not remove or change without asking Tomas (hardware lead). Bump these whenever the reply layout changes, so mixed firmware is
// rejected instead of misparsed.
enum : uint8_t { PKT_POLL2 = 0xA2, PKT_REPLY2 = 0xD5, PKT_REPLY2_HOLD = 0xD6 };

// ---------- Hub -> node commands (carried in that node's poll) ----------
enum : uint8_t { CMD_NONE = 0, CMD_IDENTIFY = 1, CMD_REBOOT = 2 };
#define CMD_ALL 0xFF

#define POLL_FLAG_FRESH 0x01   // hub has no history for this node: just send the newest sample (no haveSeq on air)
#define POLL_FLAG_MASK  0x02   // haveMask follows (set only when haveMask != 0)
#define POLL_FLAG_CMD   0x04   // cmd, cmdSeq, cmdArg follow (set only when a command is attached)
#define POLL_FLAG_HOLD_OK 0x08 // node may answer with a hold relative to haveSeq (hub has no gaps and knows that sample's value+time)

// The over-the-air layout of polls and replies lives in codec.h (explicit little-endian
// serialization). The structs below are in-memory only.

// Hub-side history cell (one per node per time slot)
struct HistCell {
  SensorData d;
  uint8_t    valid;
};

// Hub-side table entry for each node
struct NodeInfo {
  bool       seen;
  bool       tracking;          // hub has a sample history for this node
  uint16_t   bootId;
  uint32_t   lastSeenMs;
  SeqTrack   sq;                // contig (everything up to here received or given up on), mask, lost
  uint16_t   newestSeq;
  uint16_t   buffered;
  uint32_t   polls, replies;    // link quality
  uint32_t   samplesRx, backfilled;   // (lost is sq.lost)
  uint32_t   held, holdRejected;    // samples received as hold runs / hold parts ignored
  uint8_t    failStreak;
  uint8_t    triesThisCycle;
  bool       answeredThisCycle;
  bool       dueThisCycle;      // scheduled for a poll this cycle (priority polling)
  bool       statusChanged;     // status differed from the previous latest in the last reply
  uint16_t   lastPolledCycle;   // hub cycle of the last poll sent
  uint32_t   skipped;           // cycles skipped by priority polling
  float      rssi, snr;         // hub's view of the node
  int8_t     nodeRssi;          // node's view of the hub
  float      nodeSnr;
  int8_t     chipTempC;         // node chip temperature
  uint8_t    radioResets;
  SensorData s;                 // latest sample
  int64_t    latestSampleNet;   // network time of that sample (ms)
};
