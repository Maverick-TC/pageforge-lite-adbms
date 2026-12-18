// B+tree: exact page-access streams, splits and page-ID order, range scans over
// linked leaves (including empty leaves after lazy deletes), and a std::set
// reference model.
#include <gtest/gtest.h>

#include <random>
#include <set>

#include "pageforge/bplus_tree.h"
#include "test_util.h"

using namespace pageforge;
using A = std::vector<PageAccess>;
using K = std::vector<Key>;

namespace {
constexpr AccessType R = AccessType::kRead;
constexpr AccessType W = AccessType::kWrite;

struct TreeFixture {
  PoolAccessSink sink{nullptr, true};
  BPlusTree t{sink};
  A Take() {
    A out = sink.Log();
    sink = PoolAccessSink(nullptr, true);
    return out;
  }
  void InsertRange(Key lo, Key hi) {
    for (Key k = lo; k <= hi; ++k) t.Insert(k);
  }
};
}  // namespace

TEST(BPlusTree, StartIsOneEmptyRootLeafWithNoAccess) {
  TreeFixture f;
  EXPECT_EQ(f.t.Height(), 1u);
  EXPECT_EQ(f.t.NodeCount(), 1u);
  EXPECT_EQ(f.t.Root(), 1u);
  EXPECT_TRUE(f.t.IsLeaf(1));
  EXPECT_TRUE(f.sink.Log().empty());
  EXPECT_EQ(f.t.CheckInvariants(), "");
}

TEST(BPlusTree, RootLeafOperationsTouchOnePage) {
  TreeFixture f;
  f.t.Insert(10);
  EXPECT_EQ(f.Take(), (A{{1, W}}));
  EXPECT_TRUE(f.t.Get(10));
  EXPECT_EQ(f.Take(), (A{{1, R}}));
  EXPECT_FALSE(f.t.Delete(11));
  EXPECT_EQ(f.Take(), (A{{1, R}}));
  f.t.Insert(10);  // duplicate: still W leaf
  EXPECT_EQ(f.Take(), (A{{1, W}}));
  EXPECT_EQ(f.t.KeysOf(1), (K{10}));
  EXPECT_EQ(f.t.Scan(0, 100), 1u);
  EXPECT_EQ(f.Take(), (A{{1, R}}));  // no next leaf to read
  EXPECT_TRUE(f.t.Delete(10));
  EXPECT_EQ(f.Take(), (A{{1, W}}));
}

TEST(BPlusTree, FirstLeafSplitCreatesRightLeafThenRoot) {
  TreeFixture f;
  f.InsertRange(1, 5);
  EXPECT_EQ(f.Take(), (A{{1, W}, {1, W}, {1, W}, {1, W}, {1, W}, {2, W}, {3, W}}));
  EXPECT_EQ(f.t.Root(), 3u);
  EXPECT_EQ(f.t.Height(), 2u);
  EXPECT_EQ(f.t.KeysOf(3), (K{4}));
  EXPECT_EQ(f.t.ChildrenOf(3), (std::vector<PageId>{1, 2}));
  EXPECT_EQ(f.t.KeysOf(1), (K{1, 2, 3}));
  EXPECT_EQ(f.t.KeysOf(2), (K{4, 5}));
  EXPECT_EQ(f.t.NextLeafOf(1), 2u);
  EXPECT_EQ(f.t.NextLeafOf(2), BPlusTree::kNoPage);
  EXPECT_EQ(f.t.LeafSplits(), 1u);
  EXPECT_EQ(f.t.InternalSplits(), 0u);  // a new root is not an internal split
}

TEST(BPlusTree, LeafSplitWritesNewLeafThenParent) {
  TreeFixture f;
  f.InsertRange(1, 7);
  f.Take();
  f.t.Insert(8);  // leaf 2 = {4,5,6,7} + 8 -> split, new leaf 4, separator 7
  EXPECT_EQ(f.Take(), (A{{3, R}, {2, W}, {4, W}, {3, W}}));
  EXPECT_EQ(f.t.KeysOf(3), (K{4, 7}));
  EXPECT_EQ(f.t.ChildrenOf(3), (std::vector<PageId>{1, 2, 4}));
  EXPECT_EQ(f.t.NextLeafOf(2), 4u);
}

TEST(BPlusTree, InternalSplitAndNewRootPageOrder) {
  TreeFixture f;
  f.InsertRange(1, 16);
  f.Take();
  f.t.Insert(17);
  // new leaf 7, W parent 3, parent overflows -> new internal 8, then new root 9.
  EXPECT_EQ(f.Take(), (A{{3, R}, {6, W}, {7, W}, {3, W}, {8, W}, {9, W}}));
  EXPECT_EQ(f.t.Root(), 9u);
  EXPECT_EQ(f.t.Height(), 3u);
  EXPECT_EQ(f.t.KeysOf(9), (K{10}));
  EXPECT_EQ(f.t.ChildrenOf(9), (std::vector<PageId>{3, 8}));
  EXPECT_EQ(f.t.KeysOf(3), (K{4, 7}));
  EXPECT_EQ(f.t.ChildrenOf(3), (std::vector<PageId>{1, 2, 4}));
  EXPECT_EQ(f.t.KeysOf(8), (K{13, 16}));
  EXPECT_EQ(f.t.ChildrenOf(8), (std::vector<PageId>{5, 6, 7}));
  EXPECT_EQ(f.t.LeafSplits(), 5u);
  EXPECT_EQ(f.t.InternalSplits(), 1u);
  EXPECT_EQ(f.t.NodeCount(), 9u);
  EXPECT_EQ(f.t.CheckInvariants(), "");
}

TEST(BPlusTree, TinyOpsFileMatchesExpectedDump) {
  const auto ops = ReadOpsFile(pftest::SourcePath("traces/idx_tiny_btree.ops"));
  TreeFixture f;
  for (const IndexOp& op : ops) {
    switch (op.type) {
      case OpType::kInsert: f.t.Insert(op.key); break;
      case OpType::kGet: f.t.Get(op.key); break;
      case OpType::kDelete: f.t.Delete(op.key); break;
      case OpType::kScan: f.t.Scan(op.key, op.hi); break;
    }
  }
  const A expected = pftest::ReadExpectedDump(pftest::SourcePath("expected/idx_tiny_btree_page_accesses.txt"));
  ASSERT_EQ(expected.size(), 56u);
  EXPECT_EQ(pftest::DumpToString(f.sink.Log()), pftest::DumpToString(expected));
  EXPECT_EQ(f.t.Height(), 3u);
  EXPECT_EQ(f.t.NodeCount(), 9u);
  EXPECT_EQ(f.t.LeafSplits(), 5u);
  EXPECT_EQ(f.t.InternalSplits(), 1u);
  EXPECT_EQ(f.t.GetsFound(), 1u);
  EXPECT_EQ(f.t.RangeKeys(), 8u);
}

TEST(BPlusTree, RangeScanBoundsAreInclusiveAndReadNextLeafAtLeafEnd) {
  TreeFixture f;
  f.InsertRange(1, 17);  // leaves: 1[1,2,3] 2[4,5,6] 4[7,8,9] 5[10,11,12] 6[13,14,15] 7[16,17]
  f.Take();
  // hi = 6 is the last key of leaf 2, so the next leaf (4) is read, then 7 > 6 stops.
  EXPECT_EQ(f.t.Scan(4, 6), 3u);
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {2, R}, {4, R}}));
  // Both bounds inside one leaf, stop on the first key above hi.
  EXPECT_EQ(f.t.Scan(5, 5), 1u);
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {2, R}}));
  // Range past the last key: reads to the end of the chain.
  EXPECT_EQ(f.t.Scan(15, 1000), 3u);
  EXPECT_EQ(f.Take(), (A{{9, R}, {8, R}, {6, R}, {7, R}}));
  // Nothing in range.
  EXPECT_EQ(f.t.Scan(100, 200), 0u);
  EXPECT_EQ(f.t.Scan(9, 3), 0u);  // lo > hi
  EXPECT_EQ(f.t.RangeKeys(), 7u);
}

TEST(BPlusTree, LazyDeleteLeavesEmptyLeafThatScansStillCross) {
  TreeFixture f;
  f.InsertRange(1, 17);
  const std::size_t nodes = f.t.NodeCount();
  for (Key k : {7, 8, 9}) EXPECT_TRUE(f.t.Delete(k));  // leaf 4 becomes empty
  EXPECT_EQ(f.t.KeysOf(4), (K{}));
  EXPECT_EQ(f.t.NodeCount(), nodes);  // no merging
  EXPECT_EQ(f.t.Height(), 3u);
  EXPECT_EQ(f.t.KeysOf(3), (K{4, 7}));  // separators untouched
  f.Take();
  EXPECT_EQ(f.t.Scan(5, 11), 4u);  // 5, 6, 10, 11
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {2, R}, {4, R}, {5, R}}));
  // Get of a deleted key reads root..leaf and is not found.
  EXPECT_FALSE(f.t.Get(8));
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {4, R}}));
  // Starting a scan inside the empty leaf.
  EXPECT_EQ(f.t.Scan(8, 10), 1u);
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {4, R}, {5, R}}));
  // Re-inserting a deleted key goes back to the same leaf.
  f.t.Insert(8);
  EXPECT_EQ(f.Take(), (A{{9, R}, {3, R}, {4, W}}));
  EXPECT_EQ(f.t.CheckInvariants(), "");
}

TEST(BPlusTree, DescendingInsertsKeepOrderAndInvariants) {
  TreeFixture f;
  for (Key k = 300; k >= -50; --k) f.t.Insert(k);
  const K all = f.t.AllKeysInOrder();
  ASSERT_EQ(all.size(), 351u);
  EXPECT_EQ(all.front(), -50);
  EXPECT_EQ(all.back(), 300);
  EXPECT_EQ(f.t.CheckInvariants(), "");
}

TEST(BPlusTree, MatchesStdSetReferenceWithDuplicatesDeletesAndScans) {
  for (std::uint32_t seed : {11u, 12u, 13u}) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<Key> key(-200, 1500);
    std::uniform_int_distribution<int> op(0, 19);
    std::uniform_int_distribution<Key> width(0, 120);
    TreeFixture f;
    std::set<Key> ref;
    std::uint64_t found = 0, ranged = 0;
    for (int i = 0; i < 6000; ++i) {
      const Key k = key(rng);
      const int o = op(rng);
      const std::size_t before = f.sink.Log().size();
      if (o < 10) {
        f.t.Insert(k);
        ref.insert(k);
      } else if (o < 15) {
        const bool got = f.t.Get(k);
        ASSERT_EQ(got, ref.count(k) == 1);
        found += got ? 1 : 0;
        ASSERT_EQ(f.sink.Log().size() - before, f.t.Height());  // one R per level
      } else if (o < 18) {
        ASSERT_EQ(f.t.Delete(k), ref.erase(k) == 1);
      } else {
        const Key hi = k + width(rng);
        const auto expect = static_cast<std::uint64_t>(
            std::distance(ref.lower_bound(k), ref.upper_bound(hi)));
        ASSERT_EQ(f.t.Scan(k, hi), expect);
        ranged += expect;
      }
    }
    EXPECT_EQ(f.t.CheckInvariants(), "");
    EXPECT_EQ(f.t.AllKeysInOrder(), K(ref.begin(), ref.end()));
    EXPECT_EQ(f.t.GetsFound(), found);
    EXPECT_EQ(f.t.RangeKeys(), ranged);
    EXPECT_EQ(f.t.NodeCount(), 1u + f.t.LeafSplits() + f.t.InternalSplits() + (f.t.Height() - 1));
  }
}
