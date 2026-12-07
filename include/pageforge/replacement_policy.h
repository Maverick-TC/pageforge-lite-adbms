// The replacement-policy interface from Table 1 of the project brief.
//
// The buffer pool drives every policy through exactly the same calls, so the
// simulator loop never branches on the policy type:
//
//   hit : RecordAccess(page)
//   miss: BeforeLoad(page); [if pool full: v = Evict(); Remove(v);] RecordAccess(page)
//
// BeforeLoad() is the one addition to Table 1. It is a no-op for LRU, Clock
// and LRU-2. ARC needs it because its victim choice and its adaptation of p
// depend on whether the *incoming* page is in a ghost list, which must be known
// before Evict() runs.
#pragma once

#include <cstddef>
#include <string>

#include "pageforge/types.h"

namespace pageforge {

class ReplacementPolicy {
 public:
  virtual ~ReplacementPolicy() = default;

  // Called on every access to a resident page (hit) and once when a page is
  // loaded after a miss.
  virtual void RecordAccess(PageId page) = 0;

  // Called only when the pool is full on a miss. Returns the resident page to
  // remove. The pool then calls Remove() with that page.
  virtual PageId Evict() = 0;

  // Forgets a resident page that was evicted.
  virtual void Remove(PageId page) = 0;

  // Number of pages the policy tracks as resident (ghost entries excluded).
  virtual std::size_t Size() const = 0;

  // Optional hook: called on every miss, before any Evict(), with the page
  // that is about to be loaded. Default: nothing.
  virtual void BeforeLoad(PageId /*incoming*/) {}

  // Lower-case policy name as used on the command line.
  virtual std::string Name() const = 0;
};

}  // namespace pageforge
