//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// index_scan_executor.h
//
// Identification: src/include/execution/executors/index_scan_executor.h
//
// Copyright (c) 2015-20, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "common/rid.h"
#include "execution/executor_context.h"
#include "execution/executors/abstract_executor.h"
#include "execution/plans/index_scan_plan.h"
#include "storage/index/b_plus_tree_index.h"
#include "storage/table/tuple.h"

namespace bustub {

/**
 * IndexScanExecutor executes an index scan over a table.
 */

class IndexScanExecutor : public AbstractExecutor {
 public:
  /**
   * Creates a new index scan executor.
   * @param exec_ctx the executor context
   * @param plan the index scan plan to be executed
   */
  IndexScanExecutor(ExecutorContext *exec_ctx, const IndexScanPlanNode *plan);

  auto GetOutputSchema() const -> const Schema & override { return plan_->OutputSchema(); }

  void Init() override;

  auto Next(Tuple *tuple, RID *rid) -> bool override;

 private:
  /** The index scan plan node to be executed. */
  const IndexScanPlanNode *plan_;

  /** The table info */
  std::shared_ptr<TableInfo> table_info_{nullptr};

  /** The index info */
  std::shared_ptr<IndexInfo> index_info_{nullptr};

  /** The b-plus tree index */
  BPlusTreeIndexForTwoIntegerColumn *tree_{nullptr};

  /** The b-plus tree iterator for ordered scan */
  std::optional<BPlusTreeIndexIteratorForTwoIntegerColumn> tree_iter_;

  /** The RIDs for point lookup */
  std::vector<RID> rids_;

  /** The current position in the RIDs vector for point lookup */
  size_t rid_idx_{0};

  /** Whether we are doing point lookup or ordered scan */
  bool is_point_lookup_{false};
};
}  // namespace bustub
