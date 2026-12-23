// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>

namespace openforcegauge {

// Fixed-capacity FIFO. push() rejects the newest item when full; callers own
// synchronization when it is shared between tasks/callbacks.
template <typename T, size_t Capacity>
class BoundedQueue {
 public:
  BoundedQueue() : head_(0), tail_(0), size_(0), highWater_(0) {
    static_assert(Capacity > 0, "BoundedQueue capacity must be positive");
  }

  bool push(const T& value) {
    if (size_ == Capacity) return false;
    items_[tail_] = value;
    tail_ = (tail_ + 1) % Capacity;
    ++size_;
    if (size_ > highWater_) highWater_ = size_;
    return true;
  }

  bool pop(T* value) {
    if (value == nullptr || size_ == 0) return false;
    *value = items_[head_];
    head_ = (head_ + 1) % Capacity;
    --size_;
    return true;
  }

  void clear() { head_ = tail_ = size_ = 0; }
  size_t size() const { return size_; }
  size_t highWater() const { return highWater_; }

 private:
  T items_[Capacity];
  size_t head_;
  size_t tail_;
  size_t size_;
  size_t highWater_;
};

}  // namespace openforcegauge
