//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// index_scan_executor.cpp
//
// Identification: src/execution/index_scan_executor.cpp
//
// Copyright (c) 2015-19, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#include "execution/executors/index_scan_executor.h"
#include "concurrency/transaction_manager.h"
#include "execution/execution_common.h"

namespace bustub {
IndexScanExecutor::IndexScanExecutor(ExecutorContext *exec_ctx, const IndexScanPlanNode *plan)
    : AbstractExecutor(exec_ctx), plan_(plan) {}

void IndexScanExecutor::Init() {
  // Get index and table info from catalog
  index_info_ = exec_ctx_->GetCatalog()->GetIndex(plan_->index_oid_);
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->table_oid_);

  // Cast to BPlusTreeIndex
  tree_ = dynamic_cast<BPlusTreeIndexForTwoIntegerColumn *>(index_info_->index_.get());

  // Determine if this is a point lookup or ordered scan
  is_point_lookup_ = !plan_->pred_keys_.empty();

  if (is_point_lookup_) {
    // Point lookup: use ScanKey for each pred_key
    rids_.clear();
    rid_idx_ = 0;
    for (const auto &pred_key : plan_->pred_keys_) {
      // Get the constant value from the expression
      auto value = pred_key->Evaluate(nullptr, GetOutputSchema());
      std::vector<Value> key_values{value};
      Tuple key_tuple(key_values, &index_info_->key_schema_);

      std::vector<RID> result_rids;
      tree_->ScanKey(key_tuple, &result_rids, exec_ctx_->GetTransaction());
      for (const auto &rid : result_rids) {
        rids_.push_back(rid);
      }
    }
  } else {
    // Ordered scan: use iterator - use std::optional with move
    tree_iter_ = tree_->GetBeginIterator();
  }
}

auto IndexScanExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  auto txn = exec_ctx_->GetTransaction();
  auto txn_mgr = exec_ctx_->GetTransactionManager();

  if (is_point_lookup_) {
    // Point lookup mode with MVCC support
    while (rid_idx_ < rids_.size()) {
      auto current_rid = rids_[rid_idx_++];

      // Fetch the tuple from the table
      auto [meta, current_tuple] = table_info_->table_->GetTuple(current_rid);

      // Get undo link for this tuple
      auto undo_link = txn_mgr->GetUndoLink(current_rid);

      // MVCC: Collect undo logs to reconstruct the tuple visible to this transaction
      auto undo_logs_opt = CollectUndoLogs(current_rid, meta, current_tuple, undo_link, txn, txn_mgr);

      if (!undo_logs_opt.has_value()) {
        // Tuple did not exist at transaction's read timestamp
        continue;
      }

      // Reconstruct the tuple
      auto result = ReconstructTuple(&table_info_->schema_, current_tuple, meta, *undo_logs_opt);

      if (!result.has_value()) {
        // Tuple was deleted at transaction's read timestamp
        continue;
      }

      *tuple = result.value();
      *rid = current_rid;
      return true;
    }
    return false;
  }

  // Ordered scan mode with MVCC support
  while (tree_iter_.has_value() && !tree_iter_->IsEnd()) {
    auto current_rid = (*(*tree_iter_)).second;
    ++(*tree_iter_);

    // Fetch the tuple from the table
    auto [meta, current_tuple] = table_info_->table_->GetTuple(current_rid);

    // Get undo link for this tuple
    auto undo_link = txn_mgr->GetUndoLink(current_rid);

    // MVCC: Collect undo logs to reconstruct the tuple visible to this transaction
    auto undo_logs_opt = CollectUndoLogs(current_rid, meta, current_tuple, undo_link, txn, txn_mgr);

    if (!undo_logs_opt.has_value()) {
      // Tuple did not exist at transaction's read timestamp
      continue;
    }

    // Reconstruct the tuple
    auto result = ReconstructTuple(&table_info_->schema_, current_tuple, meta, *undo_logs_opt);

    if (!result.has_value()) {
      // Tuple was deleted at transaction's read timestamp
      continue;
    }

    auto visible_tuple = result.value();

    // Apply filter predicate if present
    if (plan_->filter_predicate_ != nullptr) {
      auto value = plan_->filter_predicate_->Evaluate(&visible_tuple, table_info_->schema_);
      if (value.IsNull() || !value.GetAs<bool>()) {
        continue;
      }
    }

    *tuple = visible_tuple;
    *rid = current_rid;
    return true;
  }

  return false;
}

}  // namespace bustub
