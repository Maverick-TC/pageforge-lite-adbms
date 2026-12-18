// Buffer pool core: hit/miss/eviction/write-back accounting, shared by all policies.
#include <gtest/gtest.h>

#include <stdexcept>

#include "pageforge/lru_policy.h"
#include "test_util.h"

using namespace pageforge;
using pftest::RunStats;
using pftest::T;

namespace {
const char* const kPolicies[] = {"lru", "clock", "lru2", "arc"};
}

TEST(BufferPool, RejectsZeroFramesAndNullPolicy) {
  EXPECT_THROW(BufferPool(0, std::make_unique<LruPolicy>()), std::invalid_argument);
  EXPECT_THROW(BufferPool(3, nullptr), std::invalid_argument);
}

TEST(BufferPool, EmptyTraceGivesZeroRatio) {
  for (const char* p : kPolicies) {
    const BufferStats s = RunStats({}, 3, p);
    EXPECT_EQ(s.Accesses(), 0u);
    EXPECT_EQ(FormatBufferLine(p, 3, s), std::string(p) + ",3,0,0,0,0,0.0000");
  }
}

TEST(BufferPool, OneFrameBehavesTheSameForEveryPolicy) {
  // 1 miss, 1 hit, 2 miss (evict 1), 1 miss (evict 2), 1W hit dirties 1,
  // 2 miss evicts dirty 1 -> one write-back.
  const auto trace = T("1R 1R 2R 1R 1W 2R");
  for (const char* p : kPolicies) {
    const BufferStats s = RunStats(trace, 1, p);
    EXPECT_EQ(s.hits, 2u) << p;
    EXPECT_EQ(s.misses, 4u) << p;
    EXPECT_EQ(s.evictions, 3u) << p;
    EXPECT_EQ(s.writebacks, 1u) << p;
  }
}

TEST(BufferPool, RepeatedReadsHitAfterFirstLoad) {
  for (const char* p : kPolicies) {
    const BufferStats s = RunStats(T("5R 5R 5R 5R 5R 5R 5R 5R 5R 5R"), 2, p);
    EXPECT_EQ(s.hits, 9u) << p;
    EXPECT_EQ(s.misses, 1u) << p;
    EXPECT_EQ(s.evictions, 0u) << p;
  }
}

TEST(BufferPool, DirtyOnHitAndOnLoad) {
  BufferPool pool(2, MakePolicy("lru", 2));
  EXPECT_FALSE(pool.Access(1, AccessType::kWrite));  // miss, loaded dirty
  EXPECT_TRUE(pool.IsDirty(1));
  EXPECT_FALSE(pool.Access(2, AccessType::kRead));
  EXPECT_FALSE(pool.IsDirty(2));
  EXPECT_TRUE(pool.Access(2, AccessType::kWrite));   // hit, becomes dirty
  EXPECT_TRUE(pool.IsDirty(2));
  EXPECT_TRUE(pool.Access(2, AccessType::kRead));    // read keeps it dirty
  EXPECT_TRUE(pool.IsDirty(2));
}

TEST(BufferPool, DirtyEvictionCountsOneWriteBackAndReloadIsClean) {
  BufferPool pool(1, MakePolicy("lru", 1));
  pool.Access(1, AccessType::kWrite);
  pool.Access(1, AccessType::kRead);
  pool.Access(2, AccessType::kRead);  // evicts dirty 1
  EXPECT_EQ(pool.Stats().writebacks, 1u);
  pool.Access(1, AccessType::kRead);  // reload by read: clean
  EXPECT_FALSE(pool.IsDirty(1));
  pool.Access(2, AccessType::kRead);  // evicts clean 1
  EXPECT_EQ(pool.Stats().evictions, 3u);
  EXPECT_EQ(pool.Stats().writebacks, 1u);
}

TEST(BufferPool, NoFinalFlushOfDirtyResidents) {
  for (const char* p : kPolicies) {
    const BufferStats s = RunStats(T("1W 2W 3W 1W 2W 3W"), 3, p);
    EXPECT_EQ(s.evictions, 0u) << p;
    EXPECT_EQ(s.writebacks, 0u) << p;
    EXPECT_EQ(s.hits, 3u) << p;
  }
}

TEST(BufferPool, AccountingIsCoherentOnRandomTraces) {
  for (const char* p : kPolicies) {
    for (std::size_t frames : {1u, 2u, 3u, 8u, 33u}) {
      const auto trace = pftest::RandomTrace(42u + static_cast<unsigned>(frames), 3000, 120, 20);
      BufferPool pool(frames, MakePolicy(p, frames));
      std::uint64_t loads_into_free = 0;
      for (const auto& a : trace) {
        const bool was_full = pool.ResidentCount() == frames;
        const bool hit = pool.Access(a.page, a.type);
        if (!hit && !was_full) ++loads_into_free;
        ASSERT_LE(pool.ResidentCount(), frames);
        ASSERT_EQ(pool.Policy().Size(), pool.ResidentCount());
        ASSERT_TRUE(pool.IsResident(a.page));
      }
      const BufferStats& s = pool.Stats();
      EXPECT_EQ(s.Accesses(), trace.size()) << p;
      EXPECT_EQ(s.evictions, s.misses - loads_into_free) << p;  // every other miss evicts once
      EXPECT_LE(loads_into_free, frames) << p;
      EXPECT_LE(s.writebacks, s.evictions) << p;
    }
  }
}

namespace {
// A deliberately broken policy, to prove the pool checks its victims.
class BadPolicy final : public ReplacementPolicy {
 public:
  void RecordAccess(PageId page) override { last_ = page; ++size_; }
  PageId Evict() override { return 999999; }
  void Remove(PageId) override {}
  std::size_t Size() const override { return size_; }
  std::string Name() const override { return "bad"; }

 private:
  PageId last_ = 0;
  std::size_t size_ = 0;
};
}  // namespace

TEST(BufferPool, RejectsNonResidentVictim) {
  BufferPool pool(1, std::make_unique<BadPolicy>());
  pool.Access(1, AccessType::kRead);
  EXPECT_THROW(pool.Access(2, AccessType::kRead), std::logic_error);
}

TEST(Output, RatioHasExactlyFourDecimals) {
  EXPECT_EQ(FormatRatio4(0.0), "0.0000");
  EXPECT_EQ(FormatRatio4(1.0), "1.0000");
  EXPECT_EQ(FormatRatio4(1.0 / 3.0), "0.3333");
  EXPECT_EQ(FormatRatio4(2.0 / 3.0), "0.6667");
  EXPECT_EQ(FormatRatio4(4.0 / 24.0), "0.1667");
  BufferStats s;
  s.hits = 4;
  s.misses = 20;
  s.evictions = 17;
  s.writebacks = 4;
  EXPECT_EQ(FormatBufferLine("lru", 3, s), "lru,3,4,20,17,4,0.1667");
}
