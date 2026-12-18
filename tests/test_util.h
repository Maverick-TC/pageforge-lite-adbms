// Small helpers shared by the GoogleTest files.
#pragma once

#include <cstdint>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "pageforge/buffer_pool.h"
#include "pageforge/output.h"
#include "pageforge/page_access.h"
#include "pageforge/policy_factory.h"
#include "pageforge/trace_reader.h"

#ifndef PAGEFORGE_SOURCE_DIR
#define PAGEFORGE_SOURCE_DIR "."
#endif

namespace pftest {

using pageforge::AccessType;
using pageforge::PageId;

inline std::string SourcePath(const std::string& rel) {
  return std::string(PAGEFORGE_SOURCE_DIR) + "/" + rel;
}

// Parses a compact trace such as "1R 2R 3W 1R".
inline std::vector<pageforge::TraceAccess> T(const std::string& compact) {
  std::vector<pageforge::TraceAccess> out;
  std::istringstream in(compact);
  std::string tok;
  while (in >> tok) {
    const char op = tok.back();
    const PageId page = std::stoull(tok.substr(0, tok.size() - 1));
    out.push_back({page, op == 'W' ? AccessType::kWrite : AccessType::kRead});
  }
  return out;
}

inline pageforge::BufferStats RunStats(const std::vector<pageforge::TraceAccess>& trace,
                                  std::size_t frames, const std::string& policy) {
  pageforge::BufferPool pool(frames, pageforge::MakePolicy(policy, frames));
  for (const auto& a : trace) pool.Access(a.page, a.type);
  return pool.Stats();
}

inline std::string RunLine(const std::vector<pageforge::TraceAccess>& trace, std::size_t frames,
                           const std::string& policy) {
  return pageforge::FormatBufferLine(policy, frames, RunStats(trace, frames, policy));
}

// Deterministic skewed random trace: a hot set plus a uniform tail.
inline std::vector<pageforge::TraceAccess> RandomTrace(std::uint32_t seed, std::size_t n,
                                                       PageId pages, int write_pct) {
  std::mt19937 rng(seed);
  std::uniform_int_distribution<PageId> any(0, pages - 1);
  std::uniform_int_distribution<PageId> hot(0, pages / 8 + 1);
  std::uniform_int_distribution<int> pct(0, 99);
  std::vector<pageforge::TraceAccess> out;
  for (std::size_t i = 0; i < n; ++i) {
    const PageId page = pct(rng) < 60 ? hot(rng) : any(rng);
    out.push_back({page, pct(rng) < write_pct ? AccessType::kWrite : AccessType::kRead});
  }
  return out;
}

inline std::vector<pageforge::PageAccess> ReadExpectedDump(const std::string& path) {
  std::ifstream in(path);
  std::vector<pageforge::PageAccess> out;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ls(line);
    PageId page = 0;
    char op = 0;
    ls >> page >> op;
    out.push_back({page, op == 'W' ? AccessType::kWrite : AccessType::kRead});
  }
  return out;
}

inline std::string DumpToString(const std::vector<pageforge::PageAccess>& log) {
  std::string s;
  for (const auto& a : log) {
    s += std::to_string(a.page) + " " + pageforge::AccessChar(a.type) + "\n";
  }
  return s;
}

}  // namespace pftest
