// index_sim: runs an operations file on an index whose pages go through the
// same simulated buffer pool and policies as `sim`.
//
//   index_sim <ops_file> <hash|btree> <frames> <policy> [--dump]
//
// stdout (exactly):
//   [--dump: one "<page_id> <R|W>" line per page access, in order]
//   hash,<global_depth>,<buckets>,<splits>,<doublings>,<gets_found>,<accesses>
//     or btree,<height>,<nodes>,<leaf_splits>,<internal_splits>,<gets_found>,<range_keys>,<accesses>
//   <policy>,<frames>,<hits>,<misses>,<evictions>,<writebacks>,<hit_ratio>
//
// Optional, off by default and never printed to stdout:
//   --op-stats=<file>  writes, per operation type, the number of operations,
//                      page touches, buffer hits and buffer misses as CSV
//                      (used by the experiment scripts for accesses per lookup).
// Errors go to stderr with a non-zero exit code and nothing on stdout.
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "pageforge/bplus_tree.h"
#include "pageforge/buffer_pool.h"
#include "pageforge/extendible_hash.h"
#include "pageforge/ops_reader.h"
#include "pageforge/output.h"
#include "pageforge/page_access.h"
#include "pageforge/policy_factory.h"

namespace {

using namespace pageforge;

int Usage() {
  std::cerr << "usage: index_sim <ops_file> <hash|btree> <frames> <policy> [--dump]\n"
               "  frames : positive integer\n"
               "  policy : lru | clock | lru2 | arc\n"
               "  --dump : print every page access before the two summary lines\n";
  return 2;
}

struct OpStats {
  std::uint64_t count[4] = {0, 0, 0, 0};
  std::uint64_t touches[4] = {0, 0, 0, 0};
  std::uint64_t hits[4] = {0, 0, 0, 0};
  std::uint64_t misses[4] = {0, 0, 0, 0};
};

const char* OpName(int i) {
  static const char* kNames[4] = {"insert", "get", "delete", "scan"};
  return kNames[i];
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) return Usage();
  const std::string ops_path = argv[1];
  const std::string kind = argv[2];
  const std::string frames_text = argv[3];
  const std::string policy_name = argv[4];

  bool dump = false;
  std::string op_stats_path;
  for (int i = 5; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--dump") {
      dump = true;
    } else if (arg.rfind("--op-stats=", 0) == 0 && arg.size() > 11) {
      op_stats_path = arg.substr(11);
    } else {
      std::cerr << "index_sim: unknown option '" << arg << "'\n";
      return Usage();
    }
  }

  if (kind != "hash" && kind != "btree") {
    std::cerr << "index_sim: index type must be 'hash' or 'btree', got '" << kind << "'\n";
    return Usage();
  }
  std::size_t frames = 0;
  if (!ParseFrames(frames_text, frames)) {
    std::cerr << "index_sim: invalid frame count '" << frames_text << "'\n";
    return Usage();
  }
  if (!IsKnownPolicy(policy_name)) {
    std::cerr << "index_sim: unknown policy '" << policy_name << "'\n";
    return Usage();
  }

  try {
    const std::vector<IndexOp> ops = ReadOpsFile(ops_path);
    if (kind == "hash") {
      for (const IndexOp& op : ops) {
        if (op.type == OpType::kScan) {
          throw InputError(ops_path + ":" + std::to_string(op.line) +
                           ": range scan (S) is not supported by the hash index");
        }
      }
    }

    BufferPool pool(frames, MakePolicy(policy_name, frames));
    PoolAccessSink sink(&pool, dump);
    OpStats stats;
    std::string structure;

    auto run = [&](auto& index, auto&& apply) {
      for (const IndexOp& op : ops) {
        const std::uint64_t before = sink.Touches();
        const BufferStats pool_before = pool.Stats();
        apply(index, op);
        const int t = static_cast<int>(op.type);
        ++stats.count[t];
        stats.touches[t] += sink.Touches() - before;
        stats.hits[t] += pool.Stats().hits - pool_before.hits;
        stats.misses[t] += pool.Stats().misses - pool_before.misses;
      }
    };

    if (kind == "hash") {
      ExtendibleHash index(sink);
      run(index, [](ExtendibleHash& h, const IndexOp& op) {
        switch (op.type) {
          case OpType::kInsert: h.Insert(op.key); break;
          case OpType::kGet: h.Get(op.key); break;
          case OpType::kDelete: h.Delete(op.key); break;
          case OpType::kScan: break;  // rejected above
        }
      });
      structure = "hash," + std::to_string(index.GlobalDepth()) + "," +
                  std::to_string(index.BucketCount()) + "," + std::to_string(index.Splits()) +
                  "," + std::to_string(index.Doublings()) + "," +
                  std::to_string(index.GetsFound()) + "," + std::to_string(sink.Touches());
    } else {
      BPlusTree index(sink);
      run(index, [](BPlusTree& t, const IndexOp& op) {
        switch (op.type) {
          case OpType::kInsert: t.Insert(op.key); break;
          case OpType::kGet: t.Get(op.key); break;
          case OpType::kDelete: t.Delete(op.key); break;
          case OpType::kScan: t.Scan(op.key, op.hi); break;
        }
      });
      structure = "btree," + std::to_string(index.Height()) + "," +
                  std::to_string(index.NodeCount()) + "," + std::to_string(index.LeafSplits()) +
                  "," + std::to_string(index.InternalSplits()) + "," +
                  std::to_string(index.GetsFound()) + "," + std::to_string(index.RangeKeys()) +
                  "," + std::to_string(sink.Touches());
    }

    const BufferStats& s = pool.Stats();
    if (s.Accesses() != sink.Touches()) {
      std::cerr << "index_sim: internal check failed: hits+misses != accesses\n";
      return 3;
    }

    std::string out;
    if (dump) {
      out.reserve(sink.Log().size() * 8 + 128);
      for (const PageAccess& a : sink.Log()) {
        out += std::to_string(a.page);
        out += ' ';
        out += AccessChar(a.type);
        out += '\n';
      }
    }
    out += structure + "\n";
    out += FormatBufferLine(policy_name, frames, s) + "\n";

    if (!op_stats_path.empty()) {
      std::ofstream f(op_stats_path, std::ios::binary);
      if (!f) throw InputError("cannot write op-stats file '" + op_stats_path + "'");
      f << "op,count,page_touches,hits,misses\n";
      for (int i = 0; i < 4; ++i) {
        f << OpName(i) << ',' << stats.count[i] << ',' << stats.touches[i] << ',' << stats.hits[i]
          << ',' << stats.misses[i] << '\n';
      }
    }

    UseBinaryStdout();
    std::fwrite(out.data(), 1, out.size(), stdout);
    return std::fflush(stdout) == 0 ? 0 : 1;
  } catch (const InputError& e) {
    std::cerr << "index_sim: " << e.what() << "\n";
    return 1;
  } catch (const std::exception& e) {
    std::cerr << "index_sim: error: " << e.what() << "\n";
    return 3;
  }
}
