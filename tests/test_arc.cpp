// ARC: every step of the tiny.trace worksheet (docs/ARC_tiny_worksheet.md),
// plus targeted cases: |T1| = c drop, fractional p, ghost hits are misses,
// ghost trimming is not an eviction, and invariants on random traces.
#include <gtest/gtest.h>

#include <vector>

#include "pageforge/arc_policy.h"
#include "test_util.h"

using namespace pageforge;
using L = std::vector<PageId>;
using pftest::T;

namespace {

struct ArcStep {
  PageId page;
  bool write;
  bool hit;
  double p;
  L t1, t2, b1, b2;
  long long victim;  // -1: none
};

const ArcPolicy& ArcOf(const BufferPool& pool) {
  return dynamic_cast<const ArcPolicy&>(pool.Policy());
}

void ExpectLists(const ArcPolicy& arc, const ArcStep& s, std::size_t step) {
  EXPECT_DOUBLE_EQ(arc.P(), s.p) << "step " << step;
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kT1), s.t1) << "T1 at step " << step;
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kT2), s.t2) << "T2 at step " << step;
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kB1), s.b1) << "B1 at step " << step;
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kB2), s.b2) << "B2 at step " << step;
  EXPECT_EQ(arc.CheckInvariants(), "") << "step " << step;
}

}  // namespace

TEST(Arc, TinyTraceWorksheetEveryStep) {
  // Lists LRU -> MRU after each access; c = 3.
  const std::vector<ArcStep> steps = {
      {1, false, false, 0, {1}, {}, {}, {}, -1},
      {2, false, false, 0, {1, 2}, {}, {}, {}, -1},
      {3, true, false, 0, {1, 2, 3}, {}, {}, {}, -1},
      {1, false, true, 0, {2, 3}, {1}, {}, {}, -1},
      {4, false, false, 0, {3, 4}, {1}, {2}, {}, 2},
      {2, false, false, 1, {4}, {1, 2}, {3}, {}, 3},
      {5, true, false, 1, {4, 5}, {2}, {3}, {1}, 1},
      {1, false, false, 0, {5}, {2, 1}, {3, 4}, {}, 4},
      {2, false, true, 0, {5}, {1, 2}, {3, 4}, {}, -1},
      {3, false, false, 1, {5}, {2, 3}, {4}, {1}, 1},
      {4, true, false, 2, {5}, {3, 4}, {}, {1, 2}, 2},
      {5, false, true, 2, {}, {3, 4, 5}, {}, {1, 2}, -1},
      {1, false, false, 1, {}, {4, 5, 1}, {}, {2, 3}, 3},
      {6, false, false, 1, {6}, {5, 1}, {}, {2, 3, 4}, 4},
      {2, false, false, 0, {}, {5, 1, 2}, {6}, {3, 4}, 6},
      {1, true, true, 0, {}, {5, 2, 1}, {6}, {3, 4}, -1},
      {3, false, false, 0, {}, {2, 1, 3}, {6}, {4, 5}, 5},
      {7, false, false, 0, {7}, {1, 3}, {6}, {5, 2}, 2},
      {1, false, true, 0, {7}, {3, 1}, {6}, {5, 2}, -1},
      {2, false, false, 0, {}, {3, 1, 2}, {6, 7}, {5}, 7},
      {3, false, true, 0, {}, {1, 2, 3}, {6, 7}, {5}, -1},
      {4, false, false, 0, {4}, {2, 3}, {6, 7}, {1}, 1},
      {5, false, false, 0, {5}, {2, 3}, {7, 4}, {1}, 4},
      {1, false, false, 0, {}, {2, 3, 1}, {7, 4, 5}, {}, 5},
  };
  BufferPool pool(3, MakePolicy("arc", 3));
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const ArcStep& s = steps[i];
    const std::uint64_t ev_before = pool.Stats().evictions;
    const bool hit = pool.Access(s.page, s.write ? AccessType::kWrite : AccessType::kRead);
    EXPECT_EQ(hit, s.hit) << "step " << i + 1;
    EXPECT_EQ(pool.Stats().evictions - ev_before, s.victim >= 0 ? 1u : 0u) << "step " << i + 1;
    if (s.victim >= 0) {
      EXPECT_FALSE(pool.IsResident(static_cast<PageId>(s.victim)));
    }
    ExpectLists(ArcOf(pool), s, i + 1);
  }
  EXPECT_EQ(FormatBufferLine("arc", 3, pool.Stats()), "arc,3,6,18,15,4,0.2500");
}

TEST(Arc, ColdMissWithFullT1DropsLruWithoutGhost) {
  // c = 2: 1W 2R fill T1; 3R is case IV.A with |T1| = c -> drop LRU of T1.
  BufferPool pool(2, MakePolicy("arc", 2));
  for (const auto& a : T("1W 2R 3R")) pool.Access(a.page, a.type);
  const ArcPolicy& arc = ArcOf(pool);
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kT1), (L{2, 3}));
  EXPECT_TRUE(arc.List(ArcPolicy::ListId::kB1).empty());  // no ghost added
  EXPECT_EQ(pool.Stats().evictions, 1u);                    // still one eviction
  EXPECT_EQ(pool.Stats().writebacks, 1u);                   // 1 was dirty
  EXPECT_EQ(arc.CheckInvariants(), "");
}

TEST(Arc, PIsRealValuedOnGhostHits) {
  // Found with the independent Python model: at the last access B1 holds 2
  // ghosts and B2 holds 3, so p grows by 3/2 = 1.5 (integer division would give 1).
  BufferPool pool(5, MakePolicy("arc", 5));
  const auto trace = T("2R 6R 9R 1R 2R 3R 8R 9R 6R 10R 4R 9R 8R 7R 4R 8R 5R");
  for (const auto& a : trace) pool.Access(a.page, a.type);
  const ArcPolicy& arc = ArcOf(pool);
  EXPECT_DOUBLE_EQ(arc.P(), 2.0);
  EXPECT_EQ(arc.ListSize(ArcPolicy::ListId::kB1), 2u);
  EXPECT_EQ(arc.ListSize(ArcPolicy::ListId::kB2), 3u);
  const bool hit = pool.Access(1, AccessType::kRead);  // 1 is a B1 ghost
  EXPECT_FALSE(hit);                                   // ghost hit is a miss
  EXPECT_DOUBLE_EQ(arc.P(), 3.5);
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kT2), (L{8, 1}));
  EXPECT_EQ(arc.List(ArcPolicy::ListId::kB2), (L{2, 6, 9, 4}));
  EXPECT_EQ(FormatBufferLine("arc", 5, pool.Stats()), "arc,5,5,13,8,0,0.2778");
}

TEST(Arc, PIsClampedToZeroAndC) {
  // tiny.trace step 24: B2 hit with |B1|/|B2| = 2 while p = 0 -> stays 0.
  BufferPool pool(3, MakePolicy("arc", 3));
  for (const auto& a : pftest::T("1R 2R 3W 1R 4R 2R 5W 1R 2R 3R 4W 5R 1R 6R 2R 1W 3R 7R 1R 2R 3R 4R 5R 1R")) {
    pool.Access(a.page, a.type);
    ASSERT_GE(ArcOf(pool).P(), 0.0);
    ASSERT_LE(ArcOf(pool).P(), 3.0);
  }
}

TEST(Arc, GhostTrimIsNotAnEviction) {
  // Over a long random run: evictions equal misses minus the c initial loads,
  // even though many ghost IDs are trimmed from B1/B2.
  for (std::size_t c : {1u, 2u, 4u, 9u}) {
    BufferPool pool(c, MakePolicy("arc", c));
    const auto trace = pftest::RandomTrace(static_cast<std::uint32_t>(c) * 31u, 5000, 50, 25);
    for (const auto& a : trace) {
      pool.Access(a.page, a.type);
      ASSERT_EQ(ArcOf(pool).CheckInvariants(), "") << "c=" << c;
    }
    const BufferStats& s = pool.Stats();
    EXPECT_EQ(s.evictions, s.misses - c);
    EXPECT_LE(s.writebacks, s.evictions);
  }
}

TEST(Arc, DirtyGhostReloadStartsClean) {
  // c = 1: 1W, 2R (1 -> B2 ghost, dirty write-back), 1R (B2 ghost hit, miss,
  // reloaded clean), 2R evicts 1 again without a second write-back.
  BufferPool pool(1, MakePolicy("arc", 1));
  for (const auto& a : T("1W 1R 2R 1R 2R")) pool.Access(a.page, a.type);
  EXPECT_EQ(pool.Stats().hits, 1u);
  EXPECT_EQ(pool.Stats().misses, 4u);
  EXPECT_EQ(pool.Stats().evictions, 3u);
  EXPECT_EQ(pool.Stats().writebacks, 1u);
}
