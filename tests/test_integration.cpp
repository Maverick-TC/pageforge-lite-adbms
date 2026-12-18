// Integration: the official traces and operation files through the library.
#include <gtest/gtest.h>

#include <map>
#include <set>

#include "pageforge/bplus_tree.h"
#include "pageforge/extendible_hash.h"
#include "test_util.h"

using namespace pageforge;

namespace {
const char* const kPolicies[] = {"lru", "clock", "lru2", "arc"};

std::vector<TraceAccess> Official(const std::string& name) {
  return ReadTraceFile(pftest::SourcePath("traces/" + name));
}

struct IndexRun {
  std::string structure;
  BufferStats stats;
  std::vector<PageAccess> log;
};

IndexRun RunIndex(const std::string& file, const std::string& kind, std::size_t frames,
                  const std::string& policy) {
  const auto ops = ReadOpsFile(pftest::SourcePath("traces/" + file));
  BufferPool pool(frames, MakePolicy(policy, frames));
  PoolAccessSink sink(&pool, true);
  IndexRun r;
  if (kind == "hash") {
    ExtendibleHash h(sink);
    for (const auto& op : ops) {
      if (op.type == OpType::kInsert) h.Insert(op.key);
      if (op.type == OpType::kGet) h.Get(op.key);
      if (op.type == OpType::kDelete) h.Delete(op.key);
    }
    r.structure = std::to_string(h.GlobalDepth()) + "," + std::to_string(h.BucketCount()) + "," +
                  std::to_string(h.Splits()) + "," + std::to_string(h.Doublings()) + "," +
                  std::to_string(h.GetsFound()) + "," + std::to_string(sink.Touches());
    EXPECT_EQ(h.CheckInvariants(), "");
  } else {
    BPlusTree t(sink);
    for (const auto& op : ops) {
      if (op.type == OpType::kInsert) t.Insert(op.key);
      if (op.type == OpType::kGet) t.Get(op.key);
      if (op.type == OpType::kDelete) t.Delete(op.key);
      if (op.type == OpType::kScan) t.Scan(op.key, op.hi);
    }
    r.structure = std::to_string(t.Height()) + "," + std::to_string(t.NodeCount()) + "," +
                  std::to_string(t.LeafSplits()) + "," + std::to_string(t.InternalSplits()) + "," +
                  std::to_string(t.GetsFound()) + "," + std::to_string(t.RangeKeys()) + "," +
                  std::to_string(sink.Touches());
    EXPECT_EQ(t.CheckInvariants(), "");
  }
  r.stats = pool.Stats();
  r.log = sink.Log();
  EXPECT_EQ(r.stats.Accesses(), sink.Touches());
  return r;
}
}  // namespace

TEST(Integration, TinyTraceMatchesTable5) {
  const auto trace = Official("tiny.trace");
  ASSERT_EQ(trace.size(), 24u);
  EXPECT_EQ(pftest::RunLine(trace, 3, "lru"), "lru,3,4,20,17,4,0.1667");
  EXPECT_EQ(pftest::RunLine(trace, 3, "clock"), "clock,3,3,21,18,4,0.1250");
  EXPECT_EQ(pftest::RunLine(trace, 3, "lru2"), "lru2,3,9,15,12,3,0.3750");
  EXPECT_EQ(pftest::RunLine(trace, 3, "arc"), "arc,3,6,18,15,4,0.2500");
}

TEST(Integration, OfficialTracesHaveDocumentedSizes) {
  const std::map<std::string, std::pair<std::size_t, std::size_t>> sizes = {
      {"tiny.trace", {24, 7}}, {"zipf_reads.trace", {5000, 459}},
      {"scan_pollution.trace", {2500, 330}}, {"mixed.trace", {5500, 857}}};
  for (const auto& kv : sizes) {
    const auto trace = Official(kv.first);
    std::set<PageId> distinct;
    for (const auto& a : trace) distinct.insert(a.page);
    EXPECT_EQ(trace.size(), kv.second.first) << kv.first;
    EXPECT_EQ(distinct.size(), kv.second.second) << kv.first;
  }
}

TEST(Integration, LargeTracesAreCoherentAndDeterministic) {
  for (const char* name : {"zipf_reads.trace", "scan_pollution.trace", "mixed.trace"}) {
    const auto trace = Official(name);
    for (std::size_t frames : {32u, 128u}) {
      for (const char* p : kPolicies) {
        const BufferStats a = pftest::RunStats(trace, frames, p);
        const BufferStats b = pftest::RunStats(trace, frames, p);
        EXPECT_EQ(a.Accesses(), trace.size());
        EXPECT_EQ(a.evictions, a.misses - frames) << name << " " << p;  // > frames distinct pages
        EXPECT_LE(a.writebacks, a.evictions);
        EXPECT_EQ(FormatBufferLine(p, frames, a), FormatBufferLine(p, frames, b));
      }
    }
  }
}

TEST(Integration, ReadOnlyTracesNeverWriteBack) {
  for (const char* name : {"zipf_reads.trace", "scan_pollution.trace"}) {
    for (const char* p : kPolicies) EXPECT_EQ(pftest::RunStats(Official(name), 32, p).writebacks, 0u);
  }
}

TEST(Integration, IndexStreamDoesNotDependOnPolicyOrFrames) {
  for (const auto& job : std::vector<std::pair<std::string, std::string>>{
           {"idx_tiny_hash.ops", "hash"}, {"idx_tiny_btree.ops", "btree"},
           {"idx_point.ops", "hash"}, {"idx_point.ops", "btree"}, {"idx_range.ops", "btree"}}) {
    const IndexRun base = RunIndex(job.first, job.second, 32, "lru");
    for (std::size_t frames : {1u, 32u, 128u}) {
      for (const char* p : kPolicies) {
        const IndexRun r = RunIndex(job.first, job.second, frames, p);
        EXPECT_EQ(r.structure, base.structure) << job.first << " " << p << " " << frames;
        EXPECT_TRUE(r.log == base.log) << job.first << " " << p << " " << frames;
      }
    }
  }
}

TEST(Integration, TinyIndexStructureLines) {
  EXPECT_EQ(RunIndex("idx_tiny_hash.ops", "hash", 3, "lru").structure, "3,4,2,2,1,30");
  EXPECT_EQ(RunIndex("idx_tiny_btree.ops", "btree", 3, "lru").structure, "3,9,5,1,1,8,56");
}

TEST(Integration, BothIndexesFindTheSameKeysOnIdxPoint) {
  const IndexRun h = RunIndex("idx_point.ops", "hash", 32, "lru");
  const IndexRun t = RunIndex("idx_point.ops", "btree", 32, "lru");
  // gets_found is the 5th field of the hash summary and 5th of the B+tree one.
  auto field = [](const std::string& s, int n) {
    std::size_t pos = 0;
    for (int i = 0; i < n; ++i) pos = s.find(',', pos) + 1;
    return s.substr(pos, s.find(',', pos) - pos);
  };
  EXPECT_EQ(field(h.structure, 4), field(t.structure, 4));
}
