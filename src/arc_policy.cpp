#include "pageforge/arc_policy.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace pageforge {

ArcPolicy::ArcPolicy(std::size_t capacity) : c_(capacity) {
  if (c_ == 0) throw std::invalid_argument("ARC needs at least one frame");
}

std::list<PageId>& ArcPolicy::ListRef(ListId id) {
  switch (id) {
    case ListId::kT1: return t1_;
    case ListId::kT2: return t2_;
    case ListId::kB1: return b1_;
    case ListId::kB2: return b2_;
  }
  throw std::logic_error("ARC: bad list id");
}

const std::list<PageId>& ArcPolicy::ListRef(ListId id) const {
  return const_cast<ArcPolicy*>(this)->ListRef(id);
}

std::vector<PageId> ArcPolicy::List(ListId id) const {
  const auto& l = ListRef(id);
  return {l.begin(), l.end()};
}

bool ArcPolicy::In(PageId page, ListId id) const {
  auto it = index_.find(page);
  return it != index_.end() && it->second.list == id;
}

void ArcPolicy::PushMru(ListId id, PageId page) {
  auto& l = ListRef(id);
  l.push_back(page);
  index_[page] = Entry{id, std::prev(l.end())};
}

void ArcPolicy::Erase(PageId page) {
  auto it = index_.find(page);
  if (it == index_.end()) return;
  ListRef(it->second.list).erase(it->second.pos);
  index_.erase(it);
}

// Called on every miss, before any eviction, with the page about to be loaded.
void ArcPolicy::BeforeLoad(PageId x) {
  incoming_ = x;
  has_incoming_ = true;
  plan_ = Plan::kNone;
  const double c = static_cast<double>(c_);
  const double b1 = static_cast<double>(b1_.size());
  const double b2 = static_cast<double>(b2_.size());

  if (In(x, ListId::kB1)) {  // Case II: recency ghost hit -> grow T1 target
    p_ = std::min(c, p_ + std::max(b2 / b1, 1.0));
    plan_ = Plan::kReplace;
    return;
  }
  if (In(x, ListId::kB2)) {  // Case III: frequency ghost hit -> shrink T1 target
    p_ = std::max(0.0, p_ - std::max(b1 / b2, 1.0));
    plan_ = Plan::kReplace;
    return;
  }

  // Case IV: x is in none of the four lists.
  const std::size_t l1 = t1_.size() + b1_.size();
  if (l1 == c_) {
    if (t1_.size() < c_) {  // IV.A: B1 non-empty -> drop its LRU ghost
      Erase(b1_.front());
      plan_ = Plan::kReplace;
    } else {                // IV.A: |T1| = c, B1 empty -> drop LRU of T1
      plan_ = Plan::kDropT1Lru;
    }
  } else {                  // IV.B: |L1| < c
    const std::size_t total = l1 + t2_.size() + b2_.size();
    if (total >= c_) {
      if (total == 2 * c_) Erase(b2_.front());  // directory full: drop LRU of B2
      plan_ = Plan::kReplace;
    }
    // total < c: cache not full yet, no replacement needed.
  }
}

PageId ArcPolicy::Evict() {
  if (Size() == 0) throw std::logic_error("ARC: Evict() on empty policy");
  if (!has_incoming_) throw std::logic_error("ARC: Evict() without BeforeLoad()");

  if (plan_ == Plan::kDropT1Lru) {
    pending_victim_ = t1_.front();
    pending_drop_ = true;
  } else {
    // REPLACE(x, p)
    const double t1 = static_cast<double>(t1_.size());
    const bool x_in_b2 = In(incoming_, ListId::kB2);
    if (!t1_.empty() && (t1 > p_ || (x_in_b2 && t1 == p_))) {
      pending_victim_ = t1_.front();
      pending_target_ = ListId::kB1;
    } else {
      if (t2_.empty()) throw std::logic_error("ARC: REPLACE found T2 empty");
      pending_victim_ = t2_.front();
      pending_target_ = ListId::kB2;
    }
    pending_drop_ = false;
  }
  has_pending_ = true;
  return pending_victim_;
}

void ArcPolicy::Remove(PageId page) {
  auto it = index_.find(page);
  if (it == index_.end()) return;
  const ListId where = it->second.list;
  if (where != ListId::kT1 && where != ListId::kT2) return;  // only residents

  const bool from_evict = has_pending_ && page == pending_victim_;
  Erase(page);
  if (from_evict) {
    if (!pending_drop_) PushMru(pending_target_, page);  // becomes a ghost
    has_pending_ = false;
  }
}

void ArcPolicy::RecordAccess(PageId x) {
  auto it = index_.find(x);
  if (it != index_.end() && (it->second.list == ListId::kT1 || it->second.list == ListId::kT2)) {
    // Case I: resident hit -> MRU of T2.
    Erase(x);
    PushMru(ListId::kT2, x);
    return;
  }
  // Load after a miss.
  if (it != index_.end()) {
    // Case II/III: ghost hit -> the page is now known to be re-referenced.
    Erase(x);
    PushMru(ListId::kT2, x);
  } else {
    PushMru(ListId::kT1, x);  // Case IV
  }
  has_incoming_ = false;
  plan_ = Plan::kNone;
}

std::string ArcPolicy::CheckInvariants() const {
  const std::size_t t1 = t1_.size(), t2 = t2_.size(), b1 = b1_.size(), b2 = b2_.size();
  if (t1 + t2 > c_) return "|T1|+|T2| > c";
  if (t1 + b1 > c_) return "|T1|+|B1| > c";
  if (t1 + t2 + b1 + b2 > 2 * c_) return "|T1|+|T2|+|B1|+|B2| > 2c";
  if (t1 + t2 < c_ && (b1 + b2) != 0) return "ghosts exist while cache not full";
  if (p_ < 0.0 || p_ > static_cast<double>(c_)) return "p out of [0, c]";
  if (index_.size() != t1 + t2 + b1 + b2) return "index size mismatch";
  for (ListId id : {ListId::kT1, ListId::kT2, ListId::kB1, ListId::kB2}) {
    for (PageId page : ListRef(id)) {
      auto it = index_.find(page);
      if (it == index_.end() || it->second.list != id) {
        return "page " + std::to_string(page) + " indexed in the wrong list";
      }
    }
  }
  return {};
}

}  // namespace pageforge
