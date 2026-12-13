#include "pageforge/policy_factory.h"

#include <algorithm>

#include "pageforge/arc_policy.h"
#include "pageforge/clock_policy.h"
#include "pageforge/lru2_policy.h"
#include "pageforge/lru_policy.h"

namespace pageforge {

const std::vector<std::string>& PolicyNames() {
  static const std::vector<std::string> kNames = {"lru", "clock", "lru2", "arc"};
  return kNames;
}

bool IsKnownPolicy(const std::string& name) {
  const auto& names = PolicyNames();
  return std::find(names.begin(), names.end(), name) != names.end();
}

std::unique_ptr<ReplacementPolicy> MakePolicy(const std::string& name, std::size_t frames) {
  if (name == "lru") return std::make_unique<LruPolicy>();
  if (name == "clock") return std::make_unique<ClockPolicy>(frames);
  if (name == "lru2") return std::make_unique<Lru2Policy>();
  if (name == "arc") return std::make_unique<ArcPolicy>(frames);
  return nullptr;
}

}  // namespace pageforge
