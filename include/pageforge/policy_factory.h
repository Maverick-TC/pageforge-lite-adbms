// Creates a replacement policy from its command-line name.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "pageforge/replacement_policy.h"

namespace pageforge {

// The accepted lower-case names, in report order: lru, clock, lru2, arc.
const std::vector<std::string>& PolicyNames();

bool IsKnownPolicy(const std::string& name);

// Returns nullptr for an unknown name. `frames` is the pool capacity (Clock
// needs it for its ring, ARC for c).
std::unique_ptr<ReplacementPolicy> MakePolicy(const std::string& name, std::size_t frames);

}  // namespace pageforge
