// LRU, Clock and LRU-2: exact victim choices plus a cross-check against small,
// deliberately naive oracles written independently of the production classes.
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

#include "pageforge/clock_policy.h"
#include "pageforge/lru2_policy.h"
#include "pageforge/lru_policy.h"
#include "test_util.h"

using namespace pageforge;
using pftest::T;

// ---------------------------------------------------------------- LRU
TEST(Lru, HitRefreshesRecency) {
  LruPolicy p;
  for (PageId x : {1u, 2u, 3u}) p.RecordAccess(x);
  p.RecordAccess(1);  // 1 becomes most recent
  EXPECT_EQ(p.Evict(), 2u);
  p.Remove(2);
  EXPECT_EQ(p.Size(), 2u);
  EXPECT_EQ(p.Evict(), 3u);
}

TEST(Lru, EvictOnEmptyThrows) {
  LruPolicy p;
  EXPECT_THROW(p.Evict(), std::logic_error);
}

TEST(Lru, PoolEvictsLeastRecent) {
  BufferPool pool(3, MakePolicy("lru", 3));
  for (const auto& a : T("1R 2R 3R 1R 4R")) pool.Access(a.page, a.type);
  EXPECT_FALSE(pool.IsResident(2));
  EXPECT_TRUE(pool.IsResident(1));
}

// ---------------------------------------------------------------- Clock
TEST(Clock, FillsFreeFramesInOrderAndHandStartsAtZero) {
  ClockPolicy c(3);
  for (PageId x : {7u, 8u, 9u}) c.RecordAccess(x);
  EXPECT_EQ(c.SlotPage(0), 7u);
  EXPECT_EQ(c.SlotPage(1), 8u);
  EXPECT_EQ(c.SlotPage(2), 9u);
  EXPECT_EQ(c.Hand(), 0u);
  c.RecordAccess(8);  // a hit never moves the hand
  EXPECT_EQ(c.Hand(), 0u);
}

TEST(Clock, DeterministicHandAndSecondChance) {
  BufferPool pool(3, MakePolicy("clock", 3));
  const auto& clock = dynamic_cast<const ClockPolicy&>(pool.Policy());
  for (const auto& a : T("1R 2R 3R")) pool.Access(a.page, a.type);
  // All bits are 1: the hand clears 0,1,2 and comes back to slot 0 -> victim 1.
  pool.Access(4, AccessType::kRead);
  EXPECT_FALSE(pool.IsResident(1));
  EXPECT_EQ(clock.SlotPage(0), 4u);
  EXPECT_TRUE(clock.SlotBit(0));
  EXPECT_EQ(clock.Hand(), 1u);  // one step past the new page
  EXPECT_FALSE(clock.SlotBit(1));
  EXPECT_FALSE(clock.SlotBit(2));
  // Hit on 2 sets its bit; next miss skips slot 1 (clears it) and takes slot 2.
  pool.Access(2, AccessType::kRead);
  EXPECT_EQ(clock.Hand(), 1u);
  pool.Access(5, AccessType::kRead);
  EXPECT_FALSE(pool.IsResident(3));
  EXPECT_EQ(clock.SlotPage(2), 5u);
  EXPECT_EQ(clock.Hand(), 0u);  // wrapped around
  EXPECT_FALSE(clock.SlotBit(1));
}

// ---------------------------------------------------------------- LRU-2
TEST(Lru2, ColdPagesGoFirstByEarliestFirstAccess) {
  BufferPool pool(3, MakePolicy("lru2", 3));
  // t0:1 t1:1 t2:2 t3:3 -> 2 and 3 are cold; 2 has the earliest first access.
  for (const auto& a : T("1R 1R 2R 3R 4R")) pool.Access(a.page, a.type);
  EXPECT_FALSE(pool.IsResident(2));
  EXPECT_TRUE(pool.IsResident(1));
  EXPECT_TRUE(pool.IsResident(3));
}

TEST(Lru2, ColdPageLosesEvenToOlderHotPage) {
  BufferPool pool(2, MakePolicy("lru2", 2));
  // 1 is hot but old (t0,t1); 2 is cold and recent (t2). Cold goes first.
  for (const auto& a : T("1R 1R 2R 3R")) pool.Access(a.page, a.type);
  EXPECT_FALSE(pool.IsResident(2));
  EXPECT_TRUE(pool.IsResident(1));
}

TEST(Lru2, AllHotEvictsOldestSecondMostRecentAccess) {
  BufferPool pool(3, MakePolicy("lru2", 3));
  // 1 at t0,t3,t6 keeps its last two (t3,t6); 2 at t1,t2; 3 at t4,t5.
  // Penultimate times: 1 -> t3, 2 -> t1, 3 -> t4, so 2 is the victim.
  for (const auto& a : T("1R 2R 2R 1R 3R 3R 1R 4R")) pool.Access(a.page, a.type);
  EXPECT_FALSE(pool.IsResident(2));
  EXPECT_TRUE(pool.IsResident(1));
  EXPECT_TRUE(pool.IsResident(3));
}

TEST(Lru2, HistoryIsForgottenOnEviction) {
  BufferPool pool(2, MakePolicy("lru2", 2));
  // t0,t1: page 1 is hot (penultimate t0). t2: page 2 cold. t3: 3 arrives and
  // cold 2 is evicted. t4: 2 reloads, cold 3 is evicted.
  for (const auto& a : T("1R 1R 2R 3R")) pool.Access(a.page, a.type);
  EXPECT_FALSE(pool.IsResident(2));
  pool.Access(2, AccessType::kRead);
  EXPECT_FALSE(pool.IsResident(3));
  // t5: 4 arrives. Correct LRU-2 sees 2 as cold (its t2 access was forgotten)
  // and evicts it. Had the old history been kept, 2 would look hot with
  // penultimate t2 and page 1 (penultimate t0) would wrongly be evicted.
  pool.Access(4, AccessType::kRead);
  EXPECT_FALSE(pool.IsResident(2));
  EXPECT_TRUE(pool.IsResident(1));
}

// ---------------------------------------------------------------- oracles
namespace {

// Naive oracles: O(n) scans over plain vectors, written from the brief.
class Oracle {
 public:
  virtual ~Oracle() = default;
  // Returns the victim (or -1) for an access, updating internal state.
  virtual long long Access(PageId page, bool resident, bool full) = 0;
};

class NaiveLru : public Oracle {
 public:
  long long Access(PageId page, bool resident, bool full) override {
    long long victim = -1;
    if (resident) {
      order_.erase(std::find(order_.begin(), order_.end(), page));
    } else if (full) {
      victim = static_cast<long long>(order_.front());
      order_.erase(order_.begin());
    }
    order_.push_back(page);
    return victim;
  }

 private:
  std::vector<PageId> order_;
};

class NaiveClock : public Oracle {
 public:
  explicit NaiveClock(std::size_t n) : page_(n, 0), used_(n, false), bit_(n, false) {}
  long long Access(PageId page, bool resident, bool full) override {
    for (std::size_t i = 0; i < page_.size(); ++i) {
      if (resident && used_[i] && page_[i] == page) {
        bit_[i] = true;
        return -1;
      }
    }
    if (!full) {
      for (std::size_t i = 0; i < page_.size(); ++i) {
        if (!used_[i]) {
          page_[i] = page;
          used_[i] = bit_[i] = true;
          return -1;
        }
      }
    }
    while (bit_[hand_]) {
      bit_[hand_] = false;
      hand_ = (hand_ + 1) % page_.size();
    }
    const long long victim = static_cast<long long>(page_[hand_]);
    page_[hand_] = page;
    bit_[hand_] = true;
    hand_ = (hand_ + 1) % page_.size();
    return victim;
  }

 private:
  std::vector<PageId> page_;
  std::vector<bool> used_, bit_;
  std::size_t hand_ = 0;
};

class NaiveLru2 : public Oracle {
 public:
  long long Access(PageId page, bool resident, bool full) override {
    long long victim = -1;
    if (!resident && full) {
      // Cold pages first (earliest single access), else oldest penultimate.
      bool have = false;
      bool best_cold = false;
      long long best_t = 0;
      for (const auto& kv : times_) {
        const bool cold = kv.second.size() < 2;
        const long long t = static_cast<long long>(cold ? kv.second.back() : kv.second[kv.second.size() - 2]);
        if (!have || (cold && !best_cold) || (cold == best_cold && t < best_t)) {
          have = true;
          best_cold = cold;
          best_t = t;
          victim = static_cast<long long>(kv.first);
        }
      }
      times_.erase(static_cast<PageId>(victim));
    }
    times_[page].push_back(now_++);
    return victim;
  }

 private:
  std::map<PageId, std::vector<std::uint64_t>> times_;
  std::uint64_t now_ = 0;
};

void CheckAgainstOracle(const std::string& policy, Oracle& oracle, std::size_t frames,
                        const std::vector<TraceAccess>& trace) {
  BufferPool pool(frames, MakePolicy(policy, frames));
  std::uint64_t evictions = 0;
  for (std::size_t i = 0; i < trace.size(); ++i) {
    const PageId page = trace[i].page;
    const bool resident = pool.IsResident(page);
    const bool full = pool.ResidentCount() == frames;
    const long long victim = oracle.Access(page, resident, full);
    pool.Access(page, trace[i].type);
    if (victim >= 0) {
      ++evictions;
      ASSERT_FALSE(pool.IsResident(static_cast<PageId>(victim)))
          << policy << " step " << i << ": oracle evicted " << victim;
    }
    ASSERT_EQ(pool.Stats().evictions, evictions) << policy << " step " << i;
  }
}

}  // namespace

TEST(PolicyOracle, LruClockLru2MatchNaiveVersionsOnRandomTraces) {
  for (std::uint32_t seed = 1; seed <= 6; ++seed) {
    for (std::size_t frames : {1u, 2u, 3u, 5u, 16u}) {
      const auto trace = pftest::RandomTrace(seed * 977u, 2000, 60, 15);
      NaiveLru lru;
      NaiveClock clock(frames);
      NaiveLru2 lru2;
      CheckAgainstOracle("lru", lru, frames, trace);
      CheckAgainstOracle("clock", clock, frames, trace);
      CheckAgainstOracle("lru2", lru2, frames, trace);
    }
  }
}

TEST(PolicyFactory, KnowsExactlyTheFourLowerCaseNames) {
  EXPECT_EQ(PolicyNames(), (std::vector<std::string>{"lru", "clock", "lru2", "arc"}));
  for (const auto& n : PolicyNames()) {
    auto p = MakePolicy(n, 4);
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(p->Name(), n);
  }
  EXPECT_EQ(MakePolicy("LRU", 4), nullptr);
  EXPECT_EQ(MakePolicy("fifo", 4), nullptr);
  EXPECT_FALSE(IsKnownPolicy("Arc"));
}
