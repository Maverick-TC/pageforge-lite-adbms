#include "pageforge/trace_reader.h"

#include <fstream>
#include <limits>

namespace pageforge {

std::vector<std::string> Tokenize(const std::string& line) {
  std::vector<std::string> tokens;
  std::string cur;
  for (char ch : line) {
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f') {
      if (!cur.empty()) {
        tokens.push_back(cur);
        cur.clear();
      }
    } else {
      cur.push_back(ch);
    }
  }
  if (!cur.empty()) tokens.push_back(cur);
  return tokens;
}

bool ParseUnsigned(const std::string& text, std::uint64_t& out) {
  if (text.empty() || text.size() > 20) return false;
  std::uint64_t value = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
    const auto digit = static_cast<std::uint64_t>(ch - '0');
    if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

bool ParseSigned(const std::string& text, std::int64_t& out) {
  if (text.empty()) return false;
  bool negative = false;
  std::string digits = text;
  if (text[0] == '-' || text[0] == '+') {
    negative = (text[0] == '-');
    digits = text.substr(1);
  }
  std::uint64_t magnitude = 0;
  if (!ParseUnsigned(digits, magnitude)) return false;
  const auto max_pos = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  if (negative) {
    if (magnitude > max_pos + 1) return false;
    out = (magnitude == max_pos + 1) ? std::numeric_limits<std::int64_t>::min()
                                     : -static_cast<std::int64_t>(magnitude);
  } else {
    if (magnitude > max_pos) return false;
    out = static_cast<std::int64_t>(magnitude);
  }
  return true;
}

namespace {

bool IsCommentOrBlank(const std::vector<std::string>& tokens) {
  return tokens.empty() || tokens[0][0] == '#';
}

}  // namespace

std::vector<TraceAccess> ParseTrace(std::istream& in, const std::string& source) {
  std::vector<TraceAccess> out;
  std::string line;
  std::size_t line_no = 0;
  while (std::getline(in, line)) {
    ++line_no;
    const std::vector<std::string> tokens = Tokenize(line);
    if (IsCommentOrBlank(tokens)) continue;
    const std::string where = source + ":" + std::to_string(line_no) + ": ";
    if (tokens.size() != 2) {
      throw InputError(where + "expected '<page_id> <R|W>', got '" + line + "'");
    }
    std::uint64_t page = 0;
    if (!ParseUnsigned(tokens[0], page)) {
      throw InputError(where + "invalid page id '" + tokens[0] + "'");
    }
    AccessType type;
    if (tokens[1] == "R" || tokens[1] == "r") {
      type = AccessType::kRead;
    } else if (tokens[1] == "W" || tokens[1] == "w") {
      type = AccessType::kWrite;
    } else {
      throw InputError(where + "access type must be R or W, got '" + tokens[1] + "'");
    }
    out.push_back(TraceAccess{page, type});
  }
  if (in.bad()) throw InputError(source + ": read error");
  return out;
}

std::vector<TraceAccess> ReadTraceFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw InputError("cannot open trace file '" + path + "'");
  return ParseTrace(in, path);
}

}  // namespace pageforge
