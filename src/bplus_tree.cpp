#include "pageforge/bplus_tree.h"

#include <algorithm>
#include <stdexcept>

namespace pageforge {

namespace {
// Index of the child to follow: number of separators <= key.
std::size_t ChildIndex(const std::vector<Key>& keys, Key key) {
  return static_cast<std::size_t>(std::upper_bound(keys.begin(), keys.end(), key) - keys.begin());
}
}  // namespace

BPlusTree::BPlusTree(PageAccessSink& sink) : sink_(sink) {
  nodes_.push_back(nullptr);  // page 0 is not a tree node
  root_ = NewNode(/*leaf=*/true);  // page 1, emits no access; next ID is 2
}

BPlusTree::Node& BPlusTree::NodeAt(PageId page) {
  if (page == kNoPage || page >= nodes_.size()) throw std::out_of_range("bad B+tree page");
  return *nodes_[static_cast<std::size_t>(page)];
}

const BPlusTree::Node& BPlusTree::NodeAt(PageId page) const {
  if (page == kNoPage || page >= nodes_.size()) throw std::out_of_range("bad B+tree page");
  return *nodes_[static_cast<std::size_t>(page)];
}

PageId BPlusTree::NewNode(bool leaf) {
  const auto page = static_cast<PageId>(nodes_.size());
  auto node = std::make_unique<Node>();
  node->page = page;
  node->leaf = leaf;
  nodes_.push_back(std::move(node));
  return page;
}

PageId BPlusTree::DescendInternal(Key key, std::vector<PageId>* path) {
  PageId cur = root_;
  while (!NodeAt(cur).leaf) {
    sink_.Touch(cur, AccessType::kRead);
    if (path != nullptr) path->push_back(cur);
    const Node& n = NodeAt(cur);
    cur = n.children[ChildIndex(n.keys, key)];
  }
  return cur;
}

bool BPlusTree::Get(Key key) {
  const PageId leaf = DescendInternal(key, nullptr);
  sink_.Touch(leaf, AccessType::kRead);
  const Node& n = NodeAt(leaf);
  const bool found = std::binary_search(n.keys.begin(), n.keys.end(), key);
  if (found) ++gets_found_;
  return found;
}

void BPlusTree::Insert(Key key) {
  std::vector<PageId> path;
  const PageId leaf_page = DescendInternal(key, &path);
  sink_.Touch(leaf_page, AccessType::kWrite);

  Node& leaf = NodeAt(leaf_page);
  auto pos = std::lower_bound(leaf.keys.begin(), leaf.keys.end(), key);
  if (pos != leaf.keys.end() && *pos == key) return;  // duplicate: set unchanged
  leaf.keys.insert(pos, key);
  if (leaf.keys.size() <= kMaxKeys) return;

  // Leaf split: left keeps the first 3 keys, the new right leaf takes the last 2.
  const PageId right_page = NewNode(/*leaf=*/true);
  Node& left = NodeAt(leaf_page);  // re-fetch: NewNode may reallocate the vector
  Node& right = NodeAt(right_page);
  right.keys.assign(left.keys.begin() + 3, left.keys.end());
  left.keys.resize(3);
  right.next = left.next;
  left.next = right_page;
  ++leaf_splits_;
  sink_.Touch(right_page, AccessType::kWrite);

  InsertIntoParents(path, leaf_page, right.keys.front(), right_page);
}

void BPlusTree::InsertIntoParents(std::vector<PageId>& path, PageId left, Key sep, PageId right) {
  while (!path.empty()) {
    const PageId parent_page = path.back();
    path.pop_back();
    sink_.Touch(parent_page, AccessType::kWrite);

    Node& parent = NodeAt(parent_page);
    const auto it = std::find(parent.children.begin(), parent.children.end(), left);
    if (it == parent.children.end()) throw std::logic_error("B+tree: child not under parent");
    const auto idx = it - parent.children.begin();
    // Separator goes right after the pointer to the left child.
    parent.keys.insert(parent.keys.begin() + idx, sep);
    parent.children.insert(parent.children.begin() + idx + 1, right);
    if (parent.keys.size() <= kMaxKeys) return;

    // Internal split: left keeps 2 keys / 3 children, middle key moves up,
    // new right node takes the last 2 keys / 3 children.
    const PageId new_page = NewNode(/*leaf=*/false);
    Node& l = NodeAt(parent_page);
    Node& r = NodeAt(new_page);
    const Key middle = l.keys[2];
    r.keys.assign(l.keys.begin() + 3, l.keys.end());
    r.children.assign(l.children.begin() + 3, l.children.end());
    l.keys.resize(2);
    l.children.resize(3);
    ++internal_splits_;
    sink_.Touch(new_page, AccessType::kWrite);

    left = parent_page;
    sep = middle;
    right = new_page;
  }

  // The old root split: grow the tree by one level.
  const PageId new_root = NewNode(/*leaf=*/false);
  Node& root = NodeAt(new_root);
  root.keys = {sep};
  root.children = {left, right};
  root_ = new_root;
  ++height_;
  sink_.Touch(new_root, AccessType::kWrite);
}

bool BPlusTree::Delete(Key key) {
  const PageId leaf_page = DescendInternal(key, nullptr);
  Node& leaf = NodeAt(leaf_page);
  auto pos = std::lower_bound(leaf.keys.begin(), leaf.keys.end(), key);
  if (pos == leaf.keys.end() || *pos != key) {
    sink_.Touch(leaf_page, AccessType::kRead);
    return false;
  }
  sink_.Touch(leaf_page, AccessType::kWrite);
  leaf.keys.erase(pos);  // lazy delete: separators above stay valid routers
  return true;
}

std::uint64_t BPlusTree::Scan(Key lo, Key hi) {
  PageId cur = DescendInternal(lo, nullptr);
  sink_.Touch(cur, AccessType::kRead);
  std::uint64_t found = 0;
  for (;;) {
    const Node& n = NodeAt(cur);
    bool above_hi = false;
    for (Key k : n.keys) {
      if (k > hi) {
        above_hi = true;
        break;
      }
      if (k >= lo) ++found;
    }
    // Continue only if every key here was <= hi (also when the leaf is empty).
    if (above_hi || n.next == kNoPage) break;
    cur = n.next;
    sink_.Touch(cur, AccessType::kRead);
  }
  range_keys_ += found;
  return found;
}

std::vector<Key> BPlusTree::AllKeysInOrder() const {
  PageId cur = root_;
  while (!NodeAt(cur).leaf) cur = NodeAt(cur).children.front();
  std::vector<Key> out;
  for (; cur != kNoPage; cur = NodeAt(cur).next) {
    const Node& n = NodeAt(cur);
    out.insert(out.end(), n.keys.begin(), n.keys.end());
  }
  return out;
}

std::size_t BPlusTree::LeafCount() const {
  std::size_t count = 0;
  for (std::size_t i = 1; i < nodes_.size(); ++i) {
    if (nodes_[i]->leaf) ++count;
  }
  return count;
}

std::string BPlusTree::CheckSubtree(PageId page, std::size_t depth, const Key* lo, const Key* hi,
                                    std::size_t* leaf_depth, std::vector<PageId>* leaves) const {
  const Node& n = NodeAt(page);
  const std::string at = "page " + std::to_string(page) + ": ";
  if (n.keys.size() > kMaxKeys) return at + "too many keys";
  if (!std::is_sorted(n.keys.begin(), n.keys.end()) ||
      std::adjacent_find(n.keys.begin(), n.keys.end()) != n.keys.end()) {
    return at + "keys not strictly sorted";
  }
  for (Key k : n.keys) {
    if ((lo != nullptr && k < *lo) || (hi != nullptr && k >= *hi)) return at + "key outside routing range";
  }
  if (n.leaf) {
    if (*leaf_depth == 0) *leaf_depth = depth;
    if (*leaf_depth != depth) return at + "leaves at different depths";
    leaves->push_back(page);
    return {};
  }
  if (n.keys.empty() || n.children.size() != n.keys.size() + 1) return at + "bad child count";
  for (std::size_t i = 0; i < n.children.size(); ++i) {
    const Key* clo = (i == 0) ? lo : &n.keys[i - 1];
    const Key* chi = (i == n.keys.size()) ? hi : &n.keys[i];
    std::string err = CheckSubtree(n.children[i], depth + 1, clo, chi, leaf_depth, leaves);
    if (!err.empty()) return err;
  }
  return {};
}

std::string BPlusTree::CheckInvariants() const {
  std::size_t leaf_depth = 0;
  std::vector<PageId> leaves;
  std::string err = CheckSubtree(root_, 1, nullptr, nullptr, &leaf_depth, &leaves);
  if (!err.empty()) return err;
  if (leaf_depth != height_) return "height does not match leaf depth";
  // Leaf chain must visit exactly the leaves, left to right.
  for (std::size_t i = 0; i < leaves.size(); ++i) {
    const PageId expect_next = (i + 1 < leaves.size()) ? leaves[i + 1] : kNoPage;
    if (NodeAt(leaves[i]).next != expect_next) return "broken leaf chain";
  }
  const std::vector<Key> all = AllKeysInOrder();
  if (!std::is_sorted(all.begin(), all.end())) return "leaf chain not sorted";
  return {};
}

}  // namespace pageforge
