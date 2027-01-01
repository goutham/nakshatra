#include "transpos.h"
#include "common.h"
#include "stopwatch.h"
#include "zobrist.h"

#include <iostream>
#include <optional>

uint64_t ZKey(const TTEntry& tt_entry) {
  const uint64_t& data = reinterpret_cast<const uint64_t&>(tt_entry.data);
  return tt_entry.zkey ^ data;
}

void SetZKey(int64_t zkey, TTEntry& tt_entry) {
  const uint64_t data = reinterpret_cast<const uint64_t&>(tt_entry.data);
  tt_entry.zkey = (zkey ^ data);
}

TranspositionTable::TranspositionTable(int size) : size_(size) {
  std::cout << "# Transposition table memory usage: "
            << (size_ * sizeof(TTBucket)) / (1U << 20) << " MB" << std::endl;
  tt_buckets_ = new TTBucket[size_];
}

TranspositionTable::~TranspositionTable() { delete tt_buckets_; }

std::optional<TTData> TranspositionTable::Get(U64 zkey) {
  TTBucket& bucket = tt_buckets_[hash(zkey)];
  for (int i = 0; i < 4; ++i) {
    TTEntry tt_entry = bucket.tt_entries[i].Load();
    if (tt_entry.data.is_valid() && ZKey(tt_entry) == zkey) {
      if (tt_entry.data.epoch != epoch_) {
        tt_entry.data.epoch = epoch_;
        SetZKey(zkey, tt_entry);
        bucket.tt_entries[i].Store(tt_entry);
      }
      hits_.fetch_add(1, std::memory_order_relaxed);
      return tt_entry.data;
    }
  }
  misses_.fetch_add(1, std::memory_order_relaxed);
  return std::nullopt;
}

void TranspositionTable::Put(int score, NodeType node_type, int depth, U64 zkey,
                             Move best_move) {
  TTBucket& bucket = tt_buckets_[hash(zkey)];
  TTSlot* old = nullptr;
  TTSlot* shallow = nullptr;
  uint8_t min_depth = 0;
  for (auto& slot : bucket.tt_entries) {
    const TTEntry entry = slot.Load();
    if (!entry.data.is_valid() || ZKey(entry) == zkey) {
      new_puts_.fetch_add(1, std::memory_order_relaxed);
      Set(score, node_type, depth, zkey, best_move, slot);
      return;
    }
    if (!old && entry.data.epoch < epoch_) {
      old = &slot;
    }
    if (!shallow || entry.data.depth < min_depth) {
      shallow = &slot;
      min_depth = entry.data.depth;
    }
  }
  if (old) {
    old_replace_.fetch_add(1, std::memory_order_relaxed);
    Set(score, node_type, depth, zkey, best_move, *old);
  } else {
    depth_replace_.fetch_add(1, std::memory_order_relaxed);
    Set(score, node_type, depth, zkey, best_move, *shallow);
  }
}

void TranspositionTable::Set(int score, NodeType node_type, int depth, U64 zkey,
                             Move best_move, TTSlot& slot) {
  TTEntry tt_entry{};
  tt_entry.data.best_move = best_move;
  tt_entry.data.score = score;
  tt_entry.data.depth = depth;
  tt_entry.data.epoch = epoch_;
  tt_entry.data.flags = (uint16_t(node_type) << 1) | (0x1);
  SetZKey(zkey, tt_entry);
  slot.Store(tt_entry);
}

double TranspositionTable::UtilizationFactor() const {
  unsigned int num_filled_entries = 0;
  for (int i = 0; i < size_; ++i) {
    for (int j = 0; j < 4; ++j) {
      if (tt_buckets_[i].tt_entries[j].data.load(std::memory_order_relaxed)
              .is_valid()) {
        ++num_filled_entries;
      }
    }
  }
  return (100.0 * num_filled_entries) / (size_ * 4);
}

void TranspositionTable::LogStats() const {
  using std::cout;
  using std::endl;
  const auto hits = hits_.load(std::memory_order_relaxed);
  const auto misses = misses_.load(std::memory_order_relaxed);
  const auto new_puts = new_puts_.load(std::memory_order_relaxed);
  const auto old_replace = old_replace_.load(std::memory_order_relaxed);
  const auto depth_replace = depth_replace_.load(std::memory_order_relaxed);
  cout << "# Transpos hits:\t" << hits << endl;
  cout << "# Transpos misses:\t" << misses << endl;
  cout << "# Transpos util %:\t" << UtilizationFactor() << endl;
  if (hits + misses > 0) {
    cout << "# Transpos hits %:\t" << (100.0 * (hits)) / (hits + misses)
         << endl;
  }
  cout << "# Transpos new entries:\t" << new_puts << endl;
  cout << "# Transpos old replace:\t" << old_replace << endl;
  cout << "# Transpos depth replace:\t" << depth_replace << endl;
}
