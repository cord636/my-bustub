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
  // Loop until we find a non-deleted tuple or reach the end
  while (!table_iter_->IsEnd()) {
    auto [meta, current_tuple] = table_iter_->GetTuple();
    auto current_rid = table_iter_->GetRID();

    // Move to the next tuple
    ++(*table_iter_);

    // Skip deleted tuples
    if (meta.is_deleted_) {
      continue;
    }

    // Apply filter predicate if present
    if (plan_->filter_predicate_ != nullptr) {
      auto value = plan_->filter_predicate_->Evaluate(&current_tuple, table_info_->schema_);
      if (value.IsNull() || !value.GetAs<bool>()) {
        continue;
      }
    }

    // Return the tuple
    *tuple = current_tuple;
    *rid = current_rid;
    return true;
  }

  return false;
}

}  // namespace bustub
