// Extendible hash index whose directory and buckets are simulated pages.
//
//   * directory = page 0; buckets hold at most 4 keys; hash(k) = k and the low
//     global_depth bits of k select the directory slot
//   * start: global depth 1, buckets on pages 1 and 2 (local depth 1), next
//     page ID 3; creating them emits no page access
//   * Get    : R dir, R bucket
//   * Insert : R dir; duplicate -> W bucket; room -> W bucket; full -> split
//              (W old, W new, W dir) and retry from R dir
//   * Delete : R dir; found -> W bucket, else R bucket (no merging/shrinking)
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "pageforge/ops_reader.h"
#include "pageforge/page_access.h"

namespace pageforge {

class ExtendibleHash {
 public:
  static constexpr std::size_t kBucketCapacity = 4;
  static constexpr PageId kDirectoryPage = 0;
  // Directory has 2^global_depth entries; refuse to grow beyond this.
  static constexpr unsigned kMaxGlobalDepth = 24;

  explicit ExtendibleHash(PageAccessSink& sink);

  void Insert(Key key);
  bool Get(Key key);     // counts gets_found when true
  bool Delete(Key key);  // true if the key was present

  unsigned GlobalDepth() const { return global_depth_; }
  std::size_t BucketCount() const { return buckets_.size(); }
  std::uint64_t Splits() const { return splits_; }
  std::uint64_t Doublings() const { return doublings_; }
  std::uint64_t GetsFound() const { return gets_found_; }
  std::size_t PagesCreated() const { return buckets_.size() + 1; }  // + directory

  // Inspection helpers for tests (emit no page accesses).
  std::size_t DirectorySize() const { return directory_.size(); }
  PageId DirectoryEntry(std::size_t slot) const { return buckets_.at(directory_.at(slot))->page; }
  unsigned LocalDepthOfPage(PageId page) const;
  std::vector<Key> KeysOfPage(PageId page) const;
  bool Contains(Key key) const;
  std::size_t KeyCount() const;
  // Returns an empty string when all structural invariants hold.
  std::string CheckInvariants() const;

 private:
  struct Bucket {
    PageId page;
    unsigned local_depth;
    std::vector<Key> keys;  // insertion order, no duplicates, size <= 4
  };

  std::size_t SlotOf(Key key) const;
  void Split(std::size_t bucket_index);
  const Bucket* BucketOfPage(PageId page) const;

  PageAccessSink& sink_;
  unsigned global_depth_ = 1;
  std::vector<std::unique_ptr<Bucket>> buckets_;  // in creation order
  std::vector<std::size_t> directory_;            // slot -> index into buckets_
  PageId next_page_ = 3;
  std::uint64_t splits_ = 0;
  std::uint64_t doublings_ = 0;
  std::uint64_t gets_found_ = 0;
};

}  // namespace pageforge
