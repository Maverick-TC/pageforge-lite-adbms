// B+tree index whose nodes are simulated pages.
//
//   * a node holds at most 4 keys; the child for key k is children[i] where
//     i = number of separator keys <= k (std::upper_bound)
//   * start: the root is an empty leaf on page 1, next page ID 2, height 1;
//     creating it emits no page access
//   * Get    : R every node from the root down to the leaf
//   * Insert : R each internal node on the path, W the leaf; duplicate -> stop;
//              5 keys -> leaf split (W new leaf), then internal steps
//              (W parent, and on overflow W new internal node), and W new root
//   * Delete : R each internal node, then W leaf if found (erase), else R leaf;
//              lazy: no borrowing, merging or root contraction
//   * Scan   : descend to the leaf for lo like a Get, count keys in [lo, hi];
//              while every key of the current leaf is <= hi and a next leaf
//              exists, R the next leaf; stop at the first key above hi
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "pageforge/ops_reader.h"
#include "pageforge/page_access.h"

namespace pageforge {

class BPlusTree {
 public:
  static constexpr std::size_t kMaxKeys = 4;
  static constexpr PageId kNoPage = 0;  // page 0 is never a tree node

  explicit BPlusTree(PageAccessSink& sink);

  void Insert(Key key);
  bool Get(Key key);                     // counts gets_found when true
  bool Delete(Key key);                  // true if the key was present
  std::uint64_t Scan(Key lo, Key hi);    // keys found; added to range_keys

  std::size_t Height() const { return height_; }
  std::size_t NodeCount() const { return nodes_.size() - 1; }  // slot 0 unused
  std::uint64_t LeafSplits() const { return leaf_splits_; }
  std::uint64_t InternalSplits() const { return internal_splits_; }
  std::uint64_t GetsFound() const { return gets_found_; }
  std::uint64_t RangeKeys() const { return range_keys_; }

  // Inspection helpers for tests (emit no page accesses).
  PageId Root() const { return root_; }
  bool IsLeaf(PageId page) const { return NodeAt(page).leaf; }
  std::vector<Key> KeysOf(PageId page) const { return NodeAt(page).keys; }
  std::vector<PageId> ChildrenOf(PageId page) const { return NodeAt(page).children; }
  PageId NextLeafOf(PageId page) const { return NodeAt(page).next; }
  std::vector<Key> AllKeysInOrder() const;  // via the leaf chain
  std::size_t LeafCount() const;
  // Returns an empty string when all structural invariants hold.
  std::string CheckInvariants() const;

 private:
  struct Node {
    PageId page = kNoPage;
    bool leaf = true;
    std::vector<Key> keys;
    std::vector<PageId> children;  // internal only: keys.size() + 1 entries
    PageId next = kNoPage;         // leaf only: right sibling
  };

  Node& NodeAt(PageId page);
  const Node& NodeAt(PageId page) const;
  PageId NewNode(bool leaf);
  // Descends to the leaf for `key`, touching internal nodes with R. Returns
  // the leaf page; `path` receives the internal pages from the root down.
  PageId DescendInternal(Key key, std::vector<PageId>* path);
  void InsertIntoParents(std::vector<PageId>& path, PageId left, Key sep, PageId right);
  std::string CheckSubtree(PageId page, std::size_t depth, const Key* lo, const Key* hi,
                           std::size_t* leaf_depth, std::vector<PageId>* leaves) const;

  PageAccessSink& sink_;
  std::vector<std::unique_ptr<Node>> nodes_;  // index = page ID; [0] unused
  PageId root_ = 1;
  std::size_t height_ = 1;
  std::uint64_t leaf_splits_ = 0;
  std::uint64_t internal_splits_ = 0;
  std::uint64_t gets_found_ = 0;
  std::uint64_t range_keys_ = 0;
};

}  // namespace pageforge
