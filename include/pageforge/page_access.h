// Page-touch plumbing between an index and the buffer pool.
//
// An index never caches anything itself: every node/bucket/directory touch is
// reported to a PageAccessSink, which forwards it to the one shared BufferPool
// (and optionally records it for --dump).
#pragma once

#include <cstdint>
#include <vector>

#include "pageforge/buffer_pool.h"
#include "pageforge/types.h"

namespace pageforge {

struct PageAccess {
  PageId page;
  AccessType type;
  bool operator==(const PageAccess& o) const { return page == o.page && type == o.type; }
};

class PageAccessSink {
 public:
  virtual ~PageAccessSink() = default;
  virtual void Touch(PageId page, AccessType type) = 0;
};

// Forwards each touch to a BufferPool (if any) and can keep a chronological log.
class PoolAccessSink final : public PageAccessSink {
 public:
  PoolAccessSink(BufferPool* pool, bool record) : pool_(pool), record_(record) {}

  void Touch(PageId page, AccessType type) override {
    ++touches_;
    if (record_) log_.push_back(PageAccess{page, type});
    if (pool_ != nullptr) pool_->Access(page, type);
  }

  std::uint64_t Touches() const { return touches_; }
  const std::vector<PageAccess>& Log() const { return log_; }

 private:
  BufferPool* pool_;
  bool record_;
  std::uint64_t touches_ = 0;
  std::vector<PageAccess> log_;
};

}  // namespace pageforge
