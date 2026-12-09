#include "pageforge/output.h"

#include <cstdio>

#include "pageforge/trace_reader.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace pageforge {

std::string FormatRatio4(double ratio) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.4f", ratio);
  return buf;
}

std::string FormatBufferLine(const std::string& policy, std::size_t frames,
                             const BufferStats& stats) {
  return policy + "," + std::to_string(frames) + "," + std::to_string(stats.hits) + "," +
         std::to_string(stats.misses) + "," + std::to_string(stats.evictions) + "," +
         std::to_string(stats.writebacks) + "," + FormatRatio4(stats.HitRatio());
}

bool ParseFrames(const std::string& text, std::size_t& frames) {
  std::uint64_t value = 0;
  if (!ParseUnsigned(text, value)) return false;
  if (value == 0 || value > kMaxFrames) return false;
  frames = static_cast<std::size_t>(value);
  return true;
}

void UseBinaryStdout() {
#ifdef _WIN32
  _setmode(_fileno(stdout), _O_BINARY);
#endif
}

}  // namespace pageforge
