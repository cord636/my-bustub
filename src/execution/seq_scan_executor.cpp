//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// seq_scan_executor.cpp
//
// Identification: src/execution/seq_scan_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/seq_scan_executor.h"
#include "concurrency/transaction_manager.h"
#include "execution/execution_common.h"

namespace bustub {

SeqScanExecutor::SeqScanExecutor(ExecutorContext *exec_ctx, const SeqScanPlanNode *plan)
    : AbstractExecutor(exec_ctx), plan_(plan) {}

void SeqScanExecutor::Init() {
  // Get the table info from the catalog
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetTableOid());
  table_heap_ = table_info_->table_.get();

  // Create the table iterator
  table_iter_ = std::make_unique<TableIterator>(table_heap_->MakeIterator());
}

auto SeqScanExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  auto txn = exec_ctx_->GetTransaction();
  auto txn_mgr = exec_ctx_->GetTransactionManager();

  // Loop until we find a visible tuple or reach the end
  while (!table_iter_->IsEnd()) {
    auto current_rid = table_iter_->GetRID();
    auto [meta, current_tuple] = table_iter_->GetTuple();

    // Move to the next tuple
    ++(*table_iter_);

    // Get the undo link for this tuple
    auto undo_link = txn_mgr->GetUndoLink(current_rid);

    // Collect undo logs to reconstruct the tuple visible to this transaction
    auto undo_logs_opt = CollectUndoLogs(current_rid, meta, current_tuple, undo_link, txn, txn_mgr);

    // If nullopt, the tuple did not exist at the transaction's read timestamp
    if (!undo_logs_opt.has_value()) {
      continue;
    }

    // Reconstruct the tuple
    auto reconstructed_tuple = ReconstructTuple(&table_info_->schema_, current_tuple, meta, *undo_logs_opt);

    // If nullopt, the tuple was deleted at the transaction's read timestamp
    if (!reconstructed_tuple.has_value()) {
      continue;
    }

    // Apply filter predicate if present
    if (plan_->filter_predicate_ != nullptr) {
      auto value = plan_->filter_predicate_->Evaluate(&(*reconstructed_tuple), table_info_->schema_);
      if (value.IsNull() || !value.GetAs<bool>()) {
        continue;
      }
    }

    // Return the tuple
    *tuple = *reconstructed_tuple;
    *rid = current_rid;
    return true;
  }

  return false;
}

}  // namespace bustub
