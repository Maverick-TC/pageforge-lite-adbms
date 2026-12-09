// Reader for buffer-pool trace files: one "<page_id> <R|W>" per line.
// Blank lines and lines whose first non-blank character is '#' are ignored.
#pragma once

#include <istream>
#include <stdexcept>
#include <string>
#include <vector>

#include "pageforge/types.h"

namespace pageforge {

struct TraceAccess {
  PageId page;
  AccessType type;
};

class InputError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Throws InputError("<source>:<line>: ...") on a malformed line.
std::vector<TraceAccess> ParseTrace(std::istream& in, const std::string& source);

// Opens and parses a trace file. Throws InputError if it cannot be read.
std::vector<TraceAccess> ReadTraceFile(const std::string& path);

// Strict unsigned parsing helpers shared by the readers and the CLIs.
// Return false if `text` is not a plain decimal number in range.
bool ParseUnsigned(const std::string& text, std::uint64_t& out);
bool ParseSigned(const std::string& text, std::int64_t& out);

// Splits a line into whitespace-separated tokens (spaces, tabs, '\r').
std::vector<std::string> Tokenize(const std::string& line);

}  // namespace pageforge
