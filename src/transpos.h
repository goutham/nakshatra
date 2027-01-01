#ifndef TRANSPOS_H
#define TRANSPOS_H

#include "common.h"
#include "move.h"
#include "zobrist.h"

#include <atomic>
#include <cstdio>
#include <optional>

struct TTData {
  Move best_move;
  int16_t score;
  uint8_t depth;
  uint8_t epoch;
  // LSB 0 -> 0: invalid, 1: valid
  // LSB (1, 2) -> 00: FAIL_HIGH_NODE, 01: FAIL_LOW_NODE, 10: EXACT_NODE
  uint16_t flags = 0;

  bool is_valid() const { return flags & 0x1; }

  NodeType node_type() const { return NodeType((flags >> 1) & 0x3); }
};

static_assert(sizeof(TTData) == 8);

struct TTEntry {
  U64 zkey;
  TTData data;
};

static_assert(sizeof(TTEntry) == 16);

// Each word is atomic. Readers must still validate the XOR signature because
// the two words can come from different writes.
struct TTSlot {
  std::atomic<U64> zkey{0};
  std::atomic<TTData> data{TTData{}};

  TTEntry Load() const {
    return {zkey.load(std::memory_order_relaxed),
            data.load(std::memory_order_relaxed)};
  }

  void Store(const TTEntry& entry) {
    data.store(entry.data, std::memory_order_relaxed);
    zkey.store(entry.zkey, std::memory_order_relaxed);
  }
};

static_assert(sizeof(TTSlot) == 16);

struct TTBucket {
  TTSlot tt_entries[4];
};

class TranspositionTable {
public:
  TranspositionTable(int size);
  ~TranspositionTable();

  std::optional<TTData> Get(U64 zkey);

  void Put(int score, NodeType node_type, int depth, U64 zkey, Move best_move);

  void SetEpoch(uint8_t epoch) { epoch_ = epoch; }

  void LogStats() const;

private:
  void Set(int score, NodeType node_type, int depth, U64 zkey, Move best_move,
           TTSlot& slot);

  int hash(const U64 key) const { return key % size_; }

  double UtilizationFactor() const;

  const int size_;
  TTBucket* tt_buckets_;
  uint8_t epoch_ = 0;
  std::atomic<uint64_t> hits_{0};
  std::atomic<uint64_t> misses_{0};
  std::atomic<uint64_t> new_puts_{0};
  std::atomic<uint64_t> old_replace_{0};
  std::atomic<uint64_t> depth_replace_{0};
};

#endif
