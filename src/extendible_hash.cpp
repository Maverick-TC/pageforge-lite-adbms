#include "pageforge/extendible_hash.h"

#include <algorithm>
#include <set>
#include <stdexcept>

namespace pageforge {

namespace {
// hash(k) = k. Negative keys use their two's-complement bit pattern.
std::uint64_t HashBits(Key key) { return static_cast<std::uint64_t>(key); }
}  // namespace

ExtendibleHash::ExtendibleHash(PageAccessSink& sink) : sink_(sink) {
  // Starting pages: directory (page 0) and buckets on pages 1 and 2. No access.
  buckets_.push_back(std::make_unique<Bucket>(Bucket{1, 1, {}}));
  buckets_.push_back(std::make_unique<Bucket>(Bucket{2, 1, {}}));
  directory_ = {0, 1};  // slot 0 -> page 1, slot 1 -> page 2
}

std::size_t ExtendibleHash::SlotOf(Key key) const {
  const std::uint64_t mask = (std::uint64_t{1} << global_depth_) - 1;
  return static_cast<std::size_t>(HashBits(key) & mask);
}

bool ExtendibleHash::Get(Key key) {
  sink_.Touch(kDirectoryPage, AccessType::kRead);
  const Bucket& b = *buckets_[directory_[SlotOf(key)]];
  sink_.Touch(b.page, AccessType::kRead);
  const bool found = std::find(b.keys.begin(), b.keys.end(), key) != b.keys.end();
  if (found) ++gets_found_;
  return found;
}

void ExtendibleHash::Insert(Key key) {
  for (;;) {
    sink_.Touch(kDirectoryPage, AccessType::kRead);
    const std::size_t bi = directory_[SlotOf(key)];
    Bucket& b = *buckets_[bi];
    if (std::find(b.keys.begin(), b.keys.end(), key) != b.keys.end()) {
      sink_.Touch(b.page, AccessType::kWrite);  // duplicate: still written, set unchanged
      return;
    }
    if (b.keys.size() < kBucketCapacity) {
      sink_.Touch(b.page, AccessType::kWrite);
      b.keys.push_back(key);
      return;
    }
    Split(bi);  // emits W old, W new, W dir; then retry from the directory
  }
}

void ExtendibleHash::Split(std::size_t bucket_index) {
  const unsigned old_depth = buckets_[bucket_index]->local_depth;

  if (old_depth == global_depth_) {
    if (global_depth_ >= kMaxGlobalDepth) {
      throw std::runtime_error("extendible hash: directory would exceed 2^" +
                               std::to_string(kMaxGlobalDepth) + " entries");
    }
    // Double: the new upper half is a copy of the old half.
    const std::size_t old_size = directory_.size();
    directory_.resize(old_size * 2);
    std::copy_n(directory_.begin(), old_size, directory_.begin() + static_cast<std::ptrdiff_t>(old_size));
    ++global_depth_;
    ++doublings_;
  }

  const std::size_t new_index = buckets_.size();
  buckets_.push_back(std::make_unique<Bucket>(Bucket{next_page_++, old_depth + 1, {}}));
  Bucket& old_b = *buckets_[bucket_index];
  Bucket& new_b = *buckets_[new_index];
  old_b.local_depth = old_depth + 1;

  // Keys whose bit number old_depth is 1 move to the new bucket (order kept).
  std::vector<Key> stay;
  for (Key k : old_b.keys) {
    if ((HashBits(k) >> old_depth) & 1U) {
      new_b.keys.push_back(k);
    } else {
      stay.push_back(k);
    }
  }
  old_b.keys = std::move(stay);

  // Only entries that pointed to the old bucket and have that bit set move.
  for (std::size_t slot = 0; slot < directory_.size(); ++slot) {
    if (directory_[slot] == bucket_index && ((slot >> old_depth) & 1U)) {
      directory_[slot] = new_index;
    }
  }
  ++splits_;

  sink_.Touch(old_b.page, AccessType::kWrite);
  sink_.Touch(new_b.page, AccessType::kWrite);
  sink_.Touch(kDirectoryPage, AccessType::kWrite);
}

bool ExtendibleHash::Delete(Key key) {
  sink_.Touch(kDirectoryPage, AccessType::kRead);
  Bucket& b = *buckets_[directory_[SlotOf(key)]];
  auto it = std::find(b.keys.begin(), b.keys.end(), key);
  if (it == b.keys.end()) {
    sink_.Touch(b.page, AccessType::kRead);
    return false;
  }
  sink_.Touch(b.page, AccessType::kWrite);
  b.keys.erase(it);
  return true;
}

const ExtendibleHash::Bucket* ExtendibleHash::BucketOfPage(PageId page) const {
  for (const auto& b : buckets_) {
    if (b->page == page) return b.get();
  }
  return nullptr;
}

unsigned ExtendibleHash::LocalDepthOfPage(PageId page) const {
  const Bucket* b = BucketOfPage(page);
  if (b == nullptr) throw std::out_of_range("no bucket on page " + std::to_string(page));
  return b->local_depth;
}

std::vector<Key> ExtendibleHash::KeysOfPage(PageId page) const {
  const Bucket* b = BucketOfPage(page);
  if (b == nullptr) throw std::out_of_range("no bucket on page " + std::to_string(page));
  return b->keys;
}

bool ExtendibleHash::Contains(Key key) const {
  const Bucket& b = *buckets_[directory_[SlotOf(key)]];
  return std::find(b.keys.begin(), b.keys.end(), key) != b.keys.end();
}

std::size_t ExtendibleHash::KeyCount() const {
  std::size_t n = 0;
  for (const auto& b : buckets_) n += b->keys.size();
  return n;
}

std::string ExtendibleHash::CheckInvariants() const {
  if (directory_.size() != (std::size_t{1} << global_depth_)) return "directory size != 2^gd";
  std::vector<std::size_t> refs(buckets_.size(), 0);
  std::vector<std::size_t> first_slot(buckets_.size(), 0);
  for (std::size_t slot = 0; slot < directory_.size(); ++slot) {
    const std::size_t bi = directory_[slot];
    if (bi >= buckets_.size()) return "directory entry out of range";
    const Bucket& b = *buckets_[bi];
    if (b.local_depth > global_depth_) return "local depth > global depth";
    // All aliases of one bucket agree on their low local_depth bits.
    const std::size_t mask = (std::size_t{1} << b.local_depth) - 1;
    if (refs[bi] == 0) first_slot[bi] = slot;
    if ((slot & mask) != (first_slot[bi] & mask)) {
      return "directory slot " + std::to_string(slot) + " disagrees with bucket bits";
    }
    ++refs[bi];
  }
  std::set<PageId> pages;
  for (std::size_t bi = 0; bi < buckets_.size(); ++bi) {
    const Bucket& b = *buckets_[bi];
    if (!pages.insert(b.page).second || b.page == kDirectoryPage) return "duplicate page id";
    if (refs[bi] != (std::size_t{1} << (global_depth_ - b.local_depth))) {
      return "bucket on page " + std::to_string(b.page) + " has wrong number of directory aliases";
    }
    if (b.keys.size() > kBucketCapacity) return "bucket over capacity";
    std::set<Key> uniq(b.keys.begin(), b.keys.end());
    if (uniq.size() != b.keys.size()) return "duplicate key in bucket";
    for (Key k : b.keys) {
      if (directory_[SlotOf(k)] != bi) return "key " + std::to_string(k) + " in wrong bucket";
    }
  }
  return {};
}

}  // namespace pageforge
