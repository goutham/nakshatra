#include "board.h"
#include "common.h"
#include "move.h"
#include "transpos.h"
#include "zobrist.h"
#include <gtest/gtest.h>
#include <thread>

TEST(TransposTest, VerifyEntries) {
  Board board(Variant::ANTICHESS,
              "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w - -");
  TranspositionTable t(1024);
  U64 zkey = board.ZobristKey();
  auto tdata = t.Get(zkey);
  EXPECT_FALSE(tdata);

  Move m("e2e3");
  t.Put(1000, NodeType::FAIL_HIGH_NODE, 10, zkey, m);
  EXPECT_EQ(1000, t.Get(zkey)->score);
  EXPECT_EQ(NodeType::FAIL_HIGH_NODE, t.Get(zkey)->node_type());
  EXPECT_EQ(10, t.Get(zkey)->depth);
  EXPECT_EQ(m.encoded_move(), t.Get(zkey)->best_move.encoded_move());
}

TEST(TransposTest, RefreshEpochProtectsEntryFromReplacement) {
  TranspositionTable t(1);
  for (U64 key = 1; key <= 4; ++key) {
    t.Put(100, NodeType::EXACT_NODE, 5, key, Move("e2e3"));
  }
  t.SetEpoch(1);
  auto hit = t.Get(1);
  ASSERT_TRUE(hit);
  EXPECT_EQ(1, hit->epoch);
  ASSERT_TRUE(t.Get(1));
  t.Put(200, NodeType::EXACT_NODE, 6, 5, Move("e2e4"));
  EXPECT_TRUE(t.Get(1));
  EXPECT_FALSE(t.Get(2));
  EXPECT_TRUE(t.Get(5));
}

TEST(TransposTest, ConcurrentBucketAccess) {
  TranspositionTable t(1);
  std::thread workers[4];
  for (int i = 0; i < 4; ++i) {
    workers[i] = std::thread([&t, i] {
      for (int j = 0; j < 5000; ++j) {
        const U64 key = (U64(i + 1) << 48) | (j % 8);
        t.Put(i, NodeType::EXACT_NODE, 8, key, Move());
        // Another worker may evict this position before the probe.
        if (auto hit = t.Get(key)) {
          EXPECT_EQ(i, hit->score);
        }
      }
    });
  }
  for (auto& worker : workers) {
    worker.join();
  }
  t.Put(42, NodeType::EXACT_NODE, 10, 1, Move());
  auto hit = t.Get(1);
  ASSERT_TRUE(hit);
  EXPECT_EQ(42, hit->score);
}
