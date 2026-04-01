#ifndef SRC_HPP
#define SRC_HPP

#include <cstddef>

enum class ReplacementPolicy { kDEFAULT = 0, kFIFO, kLRU, kMRU, kLRU_K };

class PageNode {
public:
  PageNode() = default;

  void Init(std::size_t page_id, std::size_t k, std::size_t time_now) {
    page_id_ = page_id;
    k_ = k;
    if (times_ == nullptr && k_ > 0) {
      times_ = new std::size_t[k_];
    }
    num_times_ = 0;
    occupied_ = true;
    join_time_ = time_now;
    RecordAccess(time_now);
  }

  void Reset() {
    occupied_ = false;
    num_times_ = 0;
    page_id_ = 0;
    join_time_ = 0;
  }

  void RecordAccess(std::size_t time_now) {
    if (!occupied_) return;
    // Shift and insert at head
    if (k_ == 0) return;
    if (num_times_ < k_) {
      for (std::size_t i = num_times_; i > 0; --i) {
        times_[i] = times_[i - 1];
      }
      times_[0] = time_now;
      num_times_ += 1;
    } else {
      for (std::size_t i = k_ - 1; i > 0; --i) {
        times_[i] = times_[i - 1];
      }
      times_[0] = time_now;
    }
  }

  bool Occupied() const { return occupied_; }
  std::size_t PageId() const { return page_id_; }
  std::size_t JoinTime() const { return join_time_; }
  std::size_t LastAccess() const { return num_times_ > 0 ? times_[0] : 0; }
  std::size_t NumTimes() const { return num_times_; }
  std::size_t KthLast(std::size_t k) const { return (num_times_ >= k && k > 0) ? times_[k - 1] : 0; }
  std::size_t FirstAccessInWindow() const { return num_times_ > 0 ? times_[num_times_ - 1] : 0; }

  void EnsureBuffer(std::size_t k) {
    if (times_ == nullptr && k > 0) {
      times_ = new std::size_t[k];
      k_ = k;
    }
  }

  void Destroy() {
    if (times_ != nullptr) {
      delete[] times_;
      times_ = nullptr;
    }
    num_times_ = 0;
    occupied_ = false;
  }

private:
  bool occupied_{false};
  std::size_t page_id_{};
  std::size_t join_time_{};
  std::size_t* times_{nullptr};
  std::size_t num_times_{0};
  std::size_t k_{0};
};

class ReplacementManager {
public:
  constexpr static std::size_t npos = static_cast<std::size_t>(-1);

  ReplacementManager() = delete;

  ReplacementManager(std::size_t max_size, std::size_t k, ReplacementPolicy default_policy)
      : capacity_(max_size), k_(k), default_policy_(default_policy) {
    nodes_ = (capacity_ > 0) ? new PageNode[capacity_] : nullptr;
  }

  ~ReplacementManager() {
    if (nodes_ != nullptr) {
      for (std::size_t i = 0; i < capacity_; ++i) {
        nodes_[i].Destroy();
      }
      delete[] nodes_;
      nodes_ = nullptr;
    }
  }

  void SwitchDefaultPolicy(ReplacementPolicy default_policy) { default_policy_ = default_policy; }

  void Visit(std::size_t page_id, std::size_t &evict_id, ReplacementPolicy policy = ReplacementPolicy::kDEFAULT) {
    evict_id = npos;
    // check if page exists
    std::size_t idx = FindIndexByPage(page_id);
    if (idx != npos) {
      ++time_counter_;
      nodes_[idx].RecordAccess(time_counter_);
      return;
    }

    // page not present
    ReplacementPolicy pol = (policy == ReplacementPolicy::kDEFAULT) ? default_policy_ : policy;
    if (Full()) {
      std::size_t evict_idx = PickEvictIndex(pol);
      if (evict_idx != npos) {
        evict_id = nodes_[evict_idx].PageId();
        // reuse slot
        ++time_counter_;
        nodes_[evict_idx].Reset();
        nodes_[evict_idx].EnsureBuffer(k_);
        nodes_[evict_idx].Init(page_id, k_, time_counter_);
      } else {
        // Should not happen when full, but guard
        ++time_counter_;
      }
    } else {
      // insert into first free slot
      std::size_t free_idx = FirstFreeIndex();
      if (free_idx != npos) {
        ++time_counter_;
        nodes_[free_idx].EnsureBuffer(k_);
        nodes_[free_idx].Init(page_id, k_, time_counter_);
        ++size_;
      } else {
        // no slot found (shouldn't happen)
        ++time_counter_;
      }
    }
  }

  bool RemovePage(std::size_t page_id) {
    std::size_t idx = FindIndexByPage(page_id);
    if (idx == npos) return false;
    nodes_[idx].Reset();
    if (size_ > 0) --size_;
    return true;
  }

  [[nodiscard]] std::size_t TryEvict(ReplacementPolicy policy = ReplacementPolicy::kDEFAULT) const {
    if (!Full()) return npos;
    ReplacementPolicy pol = (policy == ReplacementPolicy::kDEFAULT) ? default_policy_ : policy;
    std::size_t idx = PickEvictIndexConst(pol);
    if (idx == npos) return npos;
    return nodes_[idx].PageId();
  }

  [[nodiscard]] bool Empty() const { return size_ == 0; }
  [[nodiscard]] bool Full() const { return size_ >= capacity_; }
  [[nodiscard]] std::size_t Size() const { return size_; }

private:
  std::size_t FindIndexByPage(std::size_t page_id) const {
    if (nodes_ == nullptr) return npos;
    for (std::size_t i = 0; i < capacity_; ++i) {
      if (nodes_[i].Occupied() && nodes_[i].PageId() == page_id) {
        return i;
      }
    }
    return npos;
  }

  std::size_t FirstFreeIndex() const {
    if (nodes_ == nullptr) return npos;
    for (std::size_t i = 0; i < capacity_; ++i) {
      if (!nodes_[i].Occupied()) return i;
    }
    return npos;
  }

  std::size_t PickEvictIndex(ReplacementPolicy pol) {
    // non-const variant, same logic
    return PickEvictIndexConst(pol);
  }

  std::size_t PickEvictIndexConst(ReplacementPolicy pol) const {
    if (nodes_ == nullptr) return npos;
    std::size_t best_idx = npos;
    if (pol == ReplacementPolicy::kFIFO) {
      std::size_t best_join = static_cast<std::size_t>(-1);
      for (std::size_t i = 0; i < capacity_; ++i) {
        if (!nodes_[i].Occupied()) continue;
        std::size_t jt = nodes_[i].JoinTime();
        if (best_idx == npos || jt < best_join || (jt == best_join && nodes_[i].PageId() < nodes_[best_idx].PageId())) {
          best_join = jt;
          best_idx = i;
        }
      }
    } else if (pol == ReplacementPolicy::kLRU) {
      std::size_t best_time = static_cast<std::size_t>(-1);
      for (std::size_t i = 0; i < capacity_; ++i) {
        if (!nodes_[i].Occupied()) continue;
        std::size_t lt = nodes_[i].LastAccess();
        if (best_idx == npos || lt < best_time || (lt == best_time && nodes_[i].PageId() < nodes_[best_idx].PageId())) {
          best_time = lt;
          best_idx = i;
        }
      }
    } else if (pol == ReplacementPolicy::kMRU) {
      std::size_t best_time = 0;
      for (std::size_t i = 0; i < capacity_; ++i) {
        if (!nodes_[i].Occupied()) continue;
        std::size_t lt = nodes_[i].LastAccess();
        if (best_idx == npos || lt > best_time || (lt == best_time && nodes_[i].PageId() < nodes_[best_idx].PageId())) {
          best_time = lt;
          best_idx = i;
        }
      }
    } else { // kLRU_K
      // First, check if any have fewer than k accesses
      bool has_insufficient = false;
      for (std::size_t i = 0; i < capacity_; ++i) {
        if (!nodes_[i].Occupied()) continue;
        if (nodes_[i].NumTimes() < k_) { has_insufficient = true; break; }
      }
      if (has_insufficient) {
        std::size_t best_first = static_cast<std::size_t>(-1);
        for (std::size_t i = 0; i < capacity_; ++i) {
          if (!nodes_[i].Occupied()) continue;
          if (nodes_[i].NumTimes() < k_) {
            std::size_t ft = nodes_[i].FirstAccessInWindow();
            if (best_idx == npos || ft < best_first || (ft == best_first && nodes_[i].PageId() < nodes_[best_idx].PageId())) {
              best_first = ft;
              best_idx = i;
            }
          }
        }
      } else {
        std::size_t best_kth = static_cast<std::size_t>(-1);
        for (std::size_t i = 0; i < capacity_; ++i) {
          if (!nodes_[i].Occupied()) continue;
          std::size_t kt = nodes_[i].KthLast(k_);
          if (best_idx == npos || kt < best_kth || (kt == best_kth && nodes_[i].PageId() < nodes_[best_idx].PageId())) {
            best_kth = kt;
            best_idx = i;
          }
        }
      }
    }
    return best_idx;
  }

  // Members
  PageNode* nodes_{nullptr};
  std::size_t capacity_{0};
  std::size_t k_{0};
  ReplacementPolicy default_policy_{ReplacementPolicy::kFIFO};
  std::size_t size_{0};
  std::size_t time_counter_{0};
};

#endif
