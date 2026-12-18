// Extendible hash: exact page-access streams, splits, doubling, aliasing and a
// std::set reference model.
#include <gtest/gtest.h>

#include <random>
#include <set>

#include "pageforge/extendible_hash.h"
#include "test_util.h"

using namespace pageforge;
using A = std::vector<PageAccess>;

namespace {
constexpr AccessType R = AccessType::kRead;
constexpr AccessType W = AccessType::kWrite;

struct HashFixture {
  PoolAccessSink sink{nullptr, true};
  ExtendibleHash h{sink};
  A Take() {
    A out = sink.Log();
    sink = PoolAccessSink(nullptr, true);
    return out;
  }
};
}  // namespace

TEST(Hash, StartStateEmitsNoAccess) {
  HashFixture f;
  EXPECT_EQ(f.h.GlobalDepth(), 1u);
  EXPECT_EQ(f.h.BucketCount(), 2u);
  EXPECT_EQ(f.h.DirectoryEntry(0), 1u);
  EXPECT_EQ(f.h.DirectoryEntry(1), 2u);
  EXPECT_EQ(f.h.LocalDepthOfPage(1), 1u);
  EXPECT_EQ(f.h.LocalDepthOfPage(2), 1u);
  EXPECT_TRUE(f.sink.Log().empty());
  EXPECT_EQ(f.h.CheckInvariants(), "");
}

TEST(Hash, GetInsertDeleteTouches) {
  HashFixture f;
  f.h.Insert(5);  // odd -> slot 1 -> page 2
  EXPECT_EQ(f.Take(), (A{{0, R}, {2, W}}));
  EXPECT_TRUE(f.h.Get(5));
  EXPECT_EQ(f.Take(), (A{{0, R}, {2, R}}));
  EXPECT_FALSE(f.h.Get(6));
  EXPECT_EQ(f.Take(), (A{{0, R}, {1, R}}));
  EXPECT_FALSE(f.h.Delete(7));  // missing: R bucket
  EXPECT_EQ(f.Take(), (A{{0, R}, {2, R}}));
  EXPECT_TRUE(f.h.Delete(5));  // found: W bucket
  EXPECT_EQ(f.Take(), (A{{0, R}, {2, W}}));
  EXPECT_FALSE(f.h.Contains(5));
  EXPECT_EQ(f.h.GetsFound(), 1u);
}

TEST(Hash, DuplicateInsertWritesBucketButKeepsSet) {
  HashFixture f;
  for (Key k : {2, 4, 6, 8}) f.h.Insert(k);  // bucket page 1 is now full
  f.Take();
  f.h.Insert(4);  // duplicate in a full bucket: no split
  EXPECT_EQ(f.Take(), (A{{0, R}, {1, W}}));
  EXPECT_EQ(f.h.Splits(), 0u);
  EXPECT_EQ(f.h.KeyCount(), 4u);
}

TEST(Hash, RepeatedSplitsWithDoublingMatchBrief) {
  HashFixture f;
  for (Key k : {4, 8, 12, 16}) f.h.Insert(k);
  f.Take();
  f.h.Insert(20);
  // Split #1 (doubling to depth 2, all keys stay), split #2 (doubling to depth
  // 3, 4 and 12 move to page 4), then the insert lands on page 4.
  EXPECT_EQ(f.Take(), (A{{0, R}, {1, W}, {3, W}, {0, W}, {0, R}, {1, W}, {4, W}, {0, W}, {0, R}, {4, W}}));
  EXPECT_EQ(f.h.GlobalDepth(), 3u);
  EXPECT_EQ(f.h.Splits(), 2u);
  EXPECT_EQ(f.h.Doublings(), 2u);
  EXPECT_EQ(f.h.BucketCount(), 4u);
  EXPECT_EQ(f.h.KeysOfPage(1), (std::vector<Key>{8, 16}));
  EXPECT_EQ(f.h.KeysOfPage(3), (std::vector<Key>{}));
  EXPECT_EQ(f.h.KeysOfPage(4), (std::vector<Key>{4, 12, 20}));
  // Directory aliases: page 2 (local depth 1) is shared by all odd slots,
  // page 3 (local depth 2) by slots 010 and 110.
  const PageId expect_dir[8] = {1, 2, 3, 2, 4, 2, 3, 2};
  for (std::size_t s = 0; s < 8; ++s) EXPECT_EQ(f.h.DirectoryEntry(s), expect_dir[s]) << s;
  EXPECT_EQ(f.h.LocalDepthOfPage(2), 1u);
  EXPECT_EQ(f.h.LocalDepthOfPage(3), 2u);
  EXPECT_EQ(f.h.LocalDepthOfPage(1), 3u);
  EXPECT_EQ(f.h.CheckInvariants(), "");
}

TEST(Hash, SplitWithoutDoublingWhenLocalDepthIsSmaller) {
  HashFixture f;
  for (Key k : {4, 8, 12, 16, 20}) f.h.Insert(k);  // global depth 3, page 2 still depth 1
  for (Key k : {1, 3, 5, 7}) f.h.Insert(k);         // fills page 2
  f.Take();
  f.h.Insert(9);  // page 2 full, local 1 < global 3: split without doubling
  EXPECT_EQ(f.Take(), (A{{0, R}, {2, W}, {5, W}, {0, W}, {0, R}, {2, W}}));
  EXPECT_EQ(f.h.Doublings(), 2u);
  EXPECT_EQ(f.h.Splits(), 3u);
  EXPECT_EQ(f.h.GlobalDepth(), 3u);
  // bit 1 decides: 3 (011) and 7 (111) move to page 5; 1, 5, 9 stay on page 2.
  EXPECT_EQ(f.h.KeysOfPage(5), (std::vector<Key>{3, 7}));
  EXPECT_EQ(f.h.KeysOfPage(2), (std::vector<Key>{1, 5, 9}));
  EXPECT_EQ(f.h.DirectoryEntry(3), 5u);
  EXPECT_EQ(f.h.DirectoryEntry(7), 5u);
  EXPECT_EQ(f.h.DirectoryEntry(1), 2u);
  EXPECT_EQ(f.h.DirectoryEntry(5), 2u);
  EXPECT_EQ(f.h.CheckInvariants(), "");
}

TEST(Hash, TinyOpsFileMatchesExpectedDump) {
  const auto ops = ReadOpsFile(pftest::SourcePath("traces/idx_tiny_hash.ops"));
  HashFixture f;
  for (const IndexOp& op : ops) {
    if (op.type == OpType::kInsert) f.h.Insert(op.key);
    if (op.type == OpType::kGet) f.h.Get(op.key);
    if (op.type == OpType::kDelete) f.h.Delete(op.key);
  }
  const A expected = pftest::ReadExpectedDump(pftest::SourcePath("expected/idx_tiny_hash_page_accesses.txt"));
  ASSERT_EQ(expected.size(), 30u);
  EXPECT_EQ(pftest::DumpToString(f.sink.Log()), pftest::DumpToString(expected));
  EXPECT_EQ(f.h.GlobalDepth(), 3u);
  EXPECT_EQ(f.h.BucketCount(), 4u);
  EXPECT_EQ(f.h.GetsFound(), 1u);
}

TEST(Hash, NegativeKeysUseLowBits) {
  HashFixture f;
  f.h.Insert(-1);  // ...1111 -> odd slot
  f.h.Insert(-2);  // ...1110 -> even slot
  EXPECT_EQ(f.h.KeysOfPage(2), (std::vector<Key>{-1}));
  EXPECT_EQ(f.h.KeysOfPage(1), (std::vector<Key>{-2}));
  EXPECT_TRUE(f.h.Get(-1));
}

TEST(Hash, MatchesStdSetReferenceWithDuplicatesAndDeletes) {
  for (std::uint32_t seed : {1u, 2u, 3u}) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<Key> key(0, 600);
    std::uniform_int_distribution<int> op(0, 9);
    HashFixture f;
    std::set<Key> ref;
    std::uint64_t found = 0;
    for (int i = 0; i < 4000; ++i) {
      const Key k = key(rng);
      const int o = op(rng);
      const std::size_t before = f.sink.Log().size();
      if (o < 5) {
        f.h.Insert(k);
        ref.insert(k);
      } else if (o < 8) {
        const bool got = f.h.Get(k);
        ASSERT_EQ(got, ref.count(k) == 1);
        found += got ? 1 : 0;
        ASSERT_EQ(f.sink.Log().size() - before, 2u);  // exactly two touches per get
      } else {
        ASSERT_EQ(f.h.Delete(k), ref.erase(k) == 1);
        ASSERT_EQ(f.sink.Log().size() - before, 2u);
      }
      ASSERT_EQ(f.h.KeyCount(), ref.size());
    }
    EXPECT_EQ(f.h.CheckInvariants(), "");
    EXPECT_EQ(f.h.GetsFound(), found);
    for (Key k : ref) EXPECT_TRUE(f.h.Contains(k));
    EXPECT_EQ(f.h.BucketCount(), 2u + f.h.Splits());  // every split adds one bucket
  }
}
