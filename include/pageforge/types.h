// Basic shared types for PageForge Lite.
#pragma once

#include <cstdint>

namespace pageforge {

// A simulated page identifier. Pages are never stored anywhere; only their IDs
// move through the buffer pool.
using PageId = std::uint64_t;

// One page touch: R (read) or W (write, marks the page dirty).
enum class AccessType { kRead, kWrite };

inline char AccessChar(AccessType t) { return t == AccessType::kWrite ? 'W' : 'R'; }

}  // namespace pageforge
