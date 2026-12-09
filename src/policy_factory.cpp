#include "pageforge/policy_factory.h"

#include <algorithm>

#include "pageforge/lru_policy.h"

namespace pageforge {

const std::vector<std::string>& PolicyNames() {
  static const std::vector<std::string> kNames = {"lru"};
  return kNames;
}

bool IsKnownPolicy(const std::string& name) {
  const auto& names = PolicyNames();
  return std::find(names.begin(), names.end(), name) != names.end();
}

std::unique_ptr<ReplacementPolicy> MakePolicy(const std::string& name, std::size_t frames) {
  if (name == "lru") return std::make_unique<LruPolicy>();
  return nullptr;
}

}  // namespace pageforge
