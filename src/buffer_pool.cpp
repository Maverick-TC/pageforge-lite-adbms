#include "pageforge/buffer_pool.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace pageforge {

double BufferStats::HitRatio() const {
  const std::uint64_t total = Accesses();
  if (total == 0) return 0.0;
  return static_cast<double>(hits) / static_cast<double>(total);
}

BufferPool::BufferPool(std::size_t frames, std::unique_ptr<ReplacementPolicy> policy)
    : capacity_(frames), policy_(std::move(policy)) {
  if (capacity_ == 0) throw std::invalid_argument("buffer pool needs at least one frame");
  if (!policy_) throw std::invalid_argument("buffer pool needs a replacement policy");
  frames_.reserve(capacity_ < 4096 ? capacity_ : 4096);
}

bool BufferPool::IsDirty(PageId page) const {
  auto it = frames_.find(page);
  return it != frames_.end() && it->second.dirty;
}

bool BufferPool::Access(PageId page, AccessType type) {
  const bool is_write = (type == AccessType::kWrite);

  auto it = frames_.find(page);
  if (it != frames_.end()) {
    ++stats_.hits;
    policy_->RecordAccess(page);
    if (is_write) it->second.dirty = true;  // reads never clear dirty state
    return true;
  }

  ++stats_.misses;
  policy_->BeforeLoad(page);
  if (frames_.size() >= capacity_) {
    const PageId victim = policy_->Evict();
    auto v = frames_.find(victim);
    if (v == frames_.end()) {
      throw std::logic_error("policy " + policy_->Name() + " chose non-resident victim " +
                             std::to_string(victim));
    }
    ++stats_.evictions;
    if (v->second.dirty) ++stats_.writebacks;  // dirty flag leaves with the page
    frames_.erase(v);
    policy_->Remove(victim);
  }

  frames_.emplace(page, Frame{is_write});
  policy_->RecordAccess(page);

  if (policy_->Size() != frames_.size()) {
    throw std::logic_error("policy " + policy_->Name() + " tracks " +
                           std::to_string(policy_->Size()) + " pages but pool holds " +
                           std::to_string(frames_.size()));
  }
  return false;
}

}  // namespace pageforge
