// Exact grading-output formatting and small CLI helpers.
#pragma once

#include <cstddef>
#include <string>

#include "pageforge/buffer_pool.h"

namespace pageforge {

// "<policy>,<frames>,<hits>,<misses>,<evictions>,<writebacks>,<hit_ratio>"
// with hit_ratio printed with exactly four decimals. No trailing newline.
std::string FormatBufferLine(const std::string& policy, std::size_t frames,
                             const BufferStats& stats);

// Formats a ratio with exactly four decimals ("0.1667").
std::string FormatRatio4(double ratio);

// Largest frame count accepted on the command line (keeps Clock's ring and
// the hash tables at a sane size).
constexpr std::size_t kMaxFrames = std::size_t{1} << 24;

// Parses a positive frame count in [1, kMaxFrames]. Returns false otherwise.
bool ParseFrames(const std::string& text, std::size_t& frames);

// Makes stdout emit '\n' unchanged (no CRLF translation on Windows), so the
// output is byte-identical on every platform.
void UseBinaryStdout();

}  // namespace pageforge
