//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// external_merge_sort_executor.cpp
//
// Identification: src/execution/external_merge_sort_executor.cpp
//
// Copyright (c) 2015-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/external_merge_sort_executor.h"
#include <algorithm>
#include <iostream>
#include <optional>
#include <queue>
#include <vector>
#include "common/config.h"
#include "execution/plans/sort_plan.h"
#include "storage/page/page_guard.h"

namespace bustub {

template <size_t K>
ExternalMergeSortExecutor<K>::ExternalMergeSortExecutor(ExecutorContext *exec_ctx, const SortPlanNode *plan,
                                                        std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx),
      plan_(plan),
      cmp_(plan->GetOrderBy()),
      child_executor_(std::move(child_executor)) {}

template <size_t K>
void ExternalMergeSortExecutor<K>::Init() {
  child_executor_->Init();

  auto *bpm = GetExecutorContext()->GetBufferPoolManager();
  const auto &schema = GetOutputSchema();
  uint32_t tuple_size = schema.GetInlinedStorageSize();

  // Calculate how many tuples fit in one page
  uint32_t header_size = sizeof(uint32_t) * 2;
  uint32_t tuples_per_page = (BUSTUB_PAGE_SIZE - header_size) / tuple_size;

  // Phase 1: Create initial sorted runs
  // Read tuples from child and create sorted runs of size = buffer pool size
  std::vector<MergeSortRun> runs;
  std::vector<SortEntry> buffer;

  // Use a limited buffer size for creating initial runs (simulate memory constraint)
  // For simplicity, we use tuples_per_page * (K) as the buffer size to create initial runs
  size_t max_buffer_tuples = tuples_per_page * K;

  Tuple tuple;
  RID rid;
  while (child_executor_->Next(&tuple, &rid)) {
    SortKey key = GenerateSortKey(tuple, plan_->GetOrderBy(), schema);
    buffer.emplace_back(std::move(key), tuple);

    if (buffer.size() >= max_buffer_tuples) {
      // Sort the buffer and write to disk
      std::sort(buffer.begin(), buffer.end(), cmp_);
      runs.push_back(CreateSortedRun(buffer));
      buffer.clear();
    }
  }

  // Don't forget the remaining tuples in the buffer
  if (!buffer.empty()) {
    std::sort(buffer.begin(), buffer.end(), cmp_);
    runs.push_back(CreateSortedRun(buffer));
    buffer.clear();
  }

  // Handle empty input case
  if (runs.empty()) {
    final_run_ = MergeSortRun({}, bpm, &schema);
    result_iter_ = final_run_.Begin();
    result_end_ = final_run_.End();
    return;
  }

  // Phase 2: Merge runs using K-way merge until we have a single run
  while (runs.size() > 1) {
    std::vector<MergeSortRun> new_runs;

    for (size_t i = 0; i < runs.size(); i += K) {
      std::vector<MergeSortRun> to_merge;
      for (size_t j = i; j < std::min(i + K, runs.size()); j++) {
        to_merge.push_back(std::move(runs[j]));
      }

      if (to_merge.size() == 1) {
        new_runs.push_back(std::move(to_merge[0]));
      } else {
        new_runs.push_back(MergeRuns(to_merge));
        // Delete the old runs' pages
        for (auto &r : to_merge) {
          DeleteRun(r);
        }
      }
    }

    runs = std::move(new_runs);
  }

  final_run_ = std::move(runs[0]);
  result_iter_ = final_run_.Begin();
  result_end_ = final_run_.End();
}

template <size_t K>
auto ExternalMergeSortExecutor<K>::Next(Tuple *tuple, RID *rid) -> bool {
  if (result_iter_ == result_end_) {
    return false;
  }

  *tuple = *result_iter_;
  *rid = tuple->GetRid();
  ++result_iter_;
  return true;
}

template <size_t K>
auto ExternalMergeSortExecutor<K>::CreateSortedRun(std::vector<SortEntry> &entries) -> MergeSortRun {
  auto *bpm = GetExecutorContext()->GetBufferPoolManager();
  const auto &schema = GetOutputSchema();
  uint32_t tuple_size = schema.GetInlinedStorageSize();

  std::vector<page_id_t> pages;
  page_id_t current_page_id = INVALID_PAGE_ID;
  WritePageGuard current_guard;
  SortPage *current_page = nullptr;

  for (auto &entry : entries) {
    const Tuple &tuple = entry.second;

    // Check if we need a new page
    if (current_page == nullptr || !current_page->HasSpace()) {
      // Get a new page
      current_page_id = bpm->NewPage();
      current_guard = bpm->WritePage(current_page_id);
      current_page = current_guard.AsMut<SortPage>();
      current_page->Init(tuple_size);
      pages.push_back(current_page_id);
    }

    current_page->WriteTuple(tuple);
  }

  return MergeSortRun(std::move(pages), bpm, &schema);
}

template <size_t K>
auto ExternalMergeSortExecutor<K>::MergeRuns(std::vector<MergeSortRun> &runs) -> MergeSortRun {
  auto *bpm = GetExecutorContext()->GetBufferPoolManager();
  const auto &schema = GetOutputSchema();
  uint32_t tuple_size = schema.GetInlinedStorageSize();

  // Priority queue entry: (SortEntry, run_index)
  // We need a max-heap that gives us the minimum element, so we use greater<>
  using HeapEntry = std::pair<SortEntry, size_t>;
  auto heap_cmp = [this](const HeapEntry &a, const HeapEntry &b) {
    // Return true if a should come AFTER b (for min-heap behavior with std::priority_queue)
    return !cmp_(a.first, b.first);
  };
  std::priority_queue<HeapEntry, std::vector<HeapEntry>, decltype(heap_cmp)> heap(heap_cmp);

  // Initialize iterators for each run
  std::vector<MergeSortRun::Iterator> iterators;
  std::vector<MergeSortRun::Iterator> ends;
  for (auto &run : runs) {
    iterators.push_back(run.Begin());
    ends.push_back(run.End());
  }

  // Initialize the heap with the first element from each run
  for (size_t i = 0; i < runs.size(); i++) {
    if (iterators[i] != ends[i]) {
      Tuple tuple = *iterators[i];
      SortKey key = GenerateSortKey(tuple, plan_->GetOrderBy(), schema);
      heap.push({{std::move(key), std::move(tuple)}, i});
      ++iterators[i];
    }
  }

  // Merge
  std::vector<page_id_t> result_pages;
  page_id_t current_page_id = INVALID_PAGE_ID;
  WritePageGuard current_guard;
  SortPage *current_page = nullptr;

  while (!heap.empty()) {
    auto [entry, run_idx] = heap.top();
    heap.pop();

    const Tuple &tuple = entry.second;

    // Write tuple to output
    if (current_page == nullptr || !current_page->HasSpace()) {
      current_page_id = bpm->NewPage();
      current_guard = bpm->WritePage(current_page_id);
      current_page = current_guard.AsMut<SortPage>();
      current_page->Init(tuple_size);
      result_pages.push_back(current_page_id);
    }
    current_page->WriteTuple(tuple);

    // Add next tuple from the same run to the heap
    if (iterators[run_idx] != ends[run_idx]) {
      Tuple next_tuple = *iterators[run_idx];
      SortKey key = GenerateSortKey(next_tuple, plan_->GetOrderBy(), schema);
      heap.push({{std::move(key), std::move(next_tuple)}, run_idx});
      ++iterators[run_idx];
    }
  }

  return MergeSortRun(std::move(result_pages), bpm, &schema);
}

template <size_t K>
void ExternalMergeSortExecutor<K>::DeleteRun(MergeSortRun &run) {
  // The pages will be deleted when they are evicted from the buffer pool
  // For now, we don't explicitly delete them - just clear the run's reference
  (void)run;  // Suppress unused warning
}

template class ExternalMergeSortExecutor<2>;

}  // namespace bustub
