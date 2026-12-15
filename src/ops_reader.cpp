#include "pageforge/ops_reader.h"

#include <fstream>

namespace pageforge {

std::vector<IndexOp> ParseOps(std::istream& in, const std::string& source) {
  std::vector<IndexOp> ops;
  std::string line;
  std::size_t line_no = 0;
  while (std::getline(in, line)) {
    ++line_no;
    const std::vector<std::string> tok = Tokenize(line);
    if (tok.empty() || tok[0][0] == '#') continue;
    const std::string where = source + ":" + std::to_string(line_no) + ": ";

    IndexOp op{OpType::kGet, 0, 0, line_no};
    std::size_t want = 2;
    if (tok[0] == "I") {
      op.type = OpType::kInsert;
    } else if (tok[0] == "G") {
      op.type = OpType::kGet;
    } else if (tok[0] == "D") {
      op.type = OpType::kDelete;
    } else if (tok[0] == "S") {
      op.type = OpType::kScan;
      want = 3;
    } else {
      throw InputError(where + "unknown operation '" + tok[0] + "' (expected I, G, D or S)");
    }
    if (tok.size() != want) {
      throw InputError(where + "wrong number of arguments in '" + line + "'");
    }
    if (!ParseSigned(tok[1], op.key)) throw InputError(where + "invalid key '" + tok[1] + "'");
    if (want == 3 && !ParseSigned(tok[2], op.hi)) {
      throw InputError(where + "invalid key '" + tok[2] + "'");
    }
    ops.push_back(op);
  }
  if (in.bad()) throw InputError(source + ": read error");
  return ops;
}

std::vector<IndexOp> ReadOpsFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw InputError("cannot open operations file '" + path + "'");
  return ParseOps(in, path);
}

}  // namespace pageforge
