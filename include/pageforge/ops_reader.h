// Reader for index operation files:
//   I <key>      insert
//   G <key>      get
//   D <key>      delete
//   S <lo> <hi>  inclusive range scan (B+tree only)
// Keys are signed 64-bit integers. Blank and '#' lines are ignored.
#pragma once

#include <cstdint>
#include <istream>
#include <string>
#include <vector>

#include "pageforge/trace_reader.h"  // InputError

namespace pageforge {

using Key = std::int64_t;

enum class OpType { kInsert, kGet, kDelete, kScan };

struct IndexOp {
  OpType type;
  Key key;   // key, or lo for a scan
  Key hi;    // only for a scan
  std::size_t line;  // 1-based line number in the file (diagnostics)
};

std::vector<IndexOp> ParseOps(std::istream& in, const std::string& source);
std::vector<IndexOp> ReadOpsFile(const std::string& path);

}  // namespace pageforge
