//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// external_merge_sort_executor.h
//
// Identification: src/include/execution/executors/external_merge_sort_executor.h
//
// Copyright (c) 2015-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <queue>
#include <utility>
#include <vector>
#include "common/config.h"
#include "common/macros.h"
#include "execution/execution_common.h"
#include "execution/executors/abstract_executor.h"
#include "execution/plans/sort_plan.h"
#include "storage/table/tuple.h"

namespace bustub {

/**
 * Page to hold the intermediate data for external merge sort.
 *
 * Only fixed-length data will be supported in Fall 2024.
 *
 * Page layout:
 * | num_tuples (4 bytes) | tuple_size (4 bytes) | tuple_1 | tuple_2 | ... | tuple_n |
 *
 * Each tuple is stored with format:
 * | tuple_data (tuple_size bytes) |
 *
 * For fixed-length data, tuple_size = schema.GetInlinedStorageSize()
 */
class SortPage {
 public:
  /** Initialize the sort page with the given tuple size */
  void Init(uint32_t tuple_size) {
    num_tuples_ = 0;
    tuple_size_ = tuple_size;
  }

  /** Get the number of tuples in the page */
  auto GetNumTuples() const -> uint32_t { return num_tuples_; }

  /** Get the tuple size */
  auto GetTupleSize() const -> uint32_t { return tuple_size_; }

  /** Check if there is space for another tuple */
  auto HasSpace() const -> bool {
    uint32_t header_size = sizeof(uint32_t) * 2;  // num_tuples + tuple_size
    uint32_t used = header_size + num_tuples_ * tuple_size_;
    return (used + tuple_size_) <= BUSTUB_PAGE_SIZE;
  }

  /** Write a tuple to the page. Returns true if successful. */
  auto WriteTuple(const Tuple &tuple) -> bool {
    if (!HasSpace()) {
      return false;
    }
    // data_ starts right after the header (num_tuples_ and tuple_size_)
    char *dest = data_ + num_tuples_ * tuple_size_;
    memcpy(dest, tuple.GetData(), tuple.GetLength());
    num_tuples_++;
    return true;
  }

  /** Read a tuple from the page at the given index */
  auto ReadTuple(uint32_t index, const Schema *schema) const -> Tuple {
    // data_ starts right after the header (num_tuples_ and tuple_size_)
    const char *src = data_ + index * tuple_size_;
    return {RID{}, src, tuple_size_};
  }

 private:
  uint32_t num_tuples_;
  uint32_t tuple_size_;
  char data_[BUSTUB_PAGE_SIZE - sizeof(uint32_t) * 2];
};

/**
 * A data structure that holds the sorted tuples as a run during external merge sort.
 * Tuples might be stored in multiple pages, and tuples are ordered both within one page
 * and across pages.
 */
class MergeSortRun {
 public:
  MergeSortRun() = default;
  MergeSortRun(std::vector<page_id_t> pages, BufferPoolManager *bpm, const Schema *schema)
      : pages_(std::move(pages)), bpm_(bpm), schema_(schema) {}

  auto GetPageCount() -> size_t { return pages_.size(); }

  /** Iterator for iterating on the sorted tuples in one run. */
  class Iterator {
    friend class MergeSortRun;

   public:
    Iterator() = default;

    /**
     * Advance the iterator to the next tuple. If the current sort page is exhausted, move to the
     * next sort page.
     */
    auto operator++() -> Iterator & {
      tuple_idx_++;
      // Check if we need to move to the next page
      if (run_ != nullptr && page_idx_ < run_->pages_.size()) {
        auto guard = run_->bpm_->ReadPage(run_->pages_[page_idx_]);
        auto *page = guard.As<SortPage>();
        if (tuple_idx_ >= page->GetNumTuples()) {
          // Move to next page
          page_idx_++;
          tuple_idx_ = 0;
        }
      }
      return *this;
    }

    /**
     * Dereference the iterator to get the current tuple in the sorted run that the iterator is
     * pointing to.
     */
    auto operator*() -> Tuple {
      if (run_ == nullptr || page_idx_ >= run_->pages_.size()) {
        return {};
      }
      auto guard = run_->bpm_->ReadPage(run_->pages_[page_idx_]);
      auto *page = guard.As<SortPage>();
      return page->ReadTuple(tuple_idx_, run_->schema_);
    }

    /**
     * Checks whether two iterators are pointing to the same tuple in the same sorted run.
     */
    auto operator==(const Iterator &other) const -> bool {
      return run_ == other.run_ && page_idx_ == other.page_idx_ && tuple_idx_ == other.tuple_idx_;
    }

    /**
     * Checks whether two iterators are pointing to different tuples in a sorted run or iterating
     * on different sorted runs.
     */
    auto operator!=(const Iterator &other) const -> bool { return !(*this == other); }

   private:
    explicit Iterator(const MergeSortRun *run, size_t page_idx, uint32_t tuple_idx)
        : run_(run), page_idx_(page_idx), tuple_idx_(tuple_idx) {}

    /** The sorted run that the iterator is iterating on. */
    const MergeSortRun *run_{nullptr};

    /** Current page index in the run */
    size_t page_idx_{0};

    /** Current tuple index within the page */
    uint32_t tuple_idx_{0};
  };

  /**
   * Get an iterator pointing to the beginning of the sorted run, i.e. the first tuple.
   */
  auto Begin() -> Iterator { return Iterator(this, 0, 0); }

  /**
   * Get an iterator pointing to the end of the sorted run, i.e. the position after the last tuple.
   */
  auto End() -> Iterator { return Iterator(this, pages_.size(), 0); }

 private:
  /** The page IDs of the sort pages that store the sorted tuples. */
  std::vector<page_id_t> pages_;
  /**
   * The buffer pool manager used to read sort pages. The buffer pool manager is responsible for
   * deleting the sort pages when they are no longer needed.
   */
  BufferPoolManager *bpm_;
  /** The schema of tuples in this run */
  const Schema *schema_;
};

/**
 * ExternalMergeSortExecutor executes an external merge sort.
 *
 * In Fall 2024, only 2-way external merge sort is required.
 */
template <size_t K>
class ExternalMergeSortExecutor : public AbstractExecutor {
 public:
  ExternalMergeSortExecutor(ExecutorContext *exec_ctx, const SortPlanNode *plan,
                            std::unique_ptr<AbstractExecutor> &&child_executor);

  /** Initialize the external merge sort */
  void Init() override;

  /**
   * Yield the next tuple from the external merge sort.
   * @param[out] tuple The next tuple produced by the external merge sort.
   * @param[out] rid The next tuple RID produced by the external merge sort.
   * @return `true` if a tuple was produced, `false` if there are no more tuples
   */
  auto Next(Tuple *tuple, RID *rid) -> bool override;

  /** @return The output schema for the external merge sort */
  auto GetOutputSchema() const -> const Schema & override { return plan_->OutputSchema(); }

 private:
  /**
   * Create a sorted run from a vector of SortEntries, writing to disk pages.
   */
  auto CreateSortedRun(std::vector<SortEntry> &entries) -> MergeSortRun;

  /**
   * Merge K sorted runs into one sorted run.
   */
  auto MergeRuns(std::vector<MergeSortRun> &runs) -> MergeSortRun;

  /**
   * Delete pages used by a sorted run.
   */
  void DeleteRun(MergeSortRun &run);

  /** The sort plan node to be executed */
  const SortPlanNode *plan_;

  /** Compares tuples based on the order-bys */
  TupleComparator cmp_;

  /** The child executor to obtain data from */
  std::unique_ptr<AbstractExecutor> child_executor_;

  /** The final sorted run */
  MergeSortRun final_run_;

  /** Iterator for the final sorted run */
  MergeSortRun::Iterator result_iter_;

  /** Iterator end for the final sorted run */
  MergeSortRun::Iterator result_end_;
};

}  // namespace bustub
