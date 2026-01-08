//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// update_executor.cpp
//
// Identification: src/execution/update_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#include <memory>

#include "execution/executors/update_executor.h"
#include "type/value_factory.h"

namespace bustub {

UpdateExecutor::UpdateExecutor(ExecutorContext *exec_ctx, const UpdatePlanNode *plan,
                               std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void UpdateExecutor::Init() {
  // Get table info from catalog
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetTableOid()).get();
  // Initialize the child executor
  child_executor_->Init();
  // Reset the done flag
  is_done_ = false;
}

auto UpdateExecutor::Next([[maybe_unused]] Tuple *tuple, RID *rid) -> bool {
  if (is_done_) {
    return false;
  }

  // Get all indexes for this table
  auto indexes = exec_ctx_->GetCatalog()->GetTableIndexes(table_info_->name_);

  int32_t update_count = 0;
  Tuple child_tuple;
  RID child_rid;

  // Pull tuples from child executor and update them
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    // Generate the new tuple values using target expressions
    std::vector<Value> values;
    values.reserve(plan_->target_expressions_.size());
    for (const auto &expr : plan_->target_expressions_) {
      values.push_back(expr->Evaluate(&child_tuple, child_executor_->GetOutputSchema()));
    }
    Tuple new_tuple(values, &table_info_->schema_);

    // Step 1: Delete old tuple from indexes
    for (auto &index_info : indexes) {
      auto old_key = child_tuple.KeyFromTuple(table_info_->schema_, index_info->key_schema_,
                                              index_info->index_->GetKeyAttrs());
      index_info->index_->DeleteEntry(old_key, child_rid, exec_ctx_->GetTransaction());
    }

    // Step 2: Mark old tuple as deleted
    TupleMeta delete_meta{0, true};
    table_info_->table_->UpdateTupleMeta(delete_meta, child_rid);

    // Step 3: Insert new tuple
    TupleMeta insert_meta{0, false};
    auto new_rid = table_info_->table_->InsertTuple(insert_meta, new_tuple);

    // Step 4: Insert new tuple into indexes
    if (new_rid.has_value()) {
      for (auto &index_info : indexes) {
        auto new_key = new_tuple.KeyFromTuple(table_info_->schema_, index_info->key_schema_,
                                              index_info->index_->GetKeyAttrs());
        index_info->index_->InsertEntry(new_key, new_rid.value(), exec_ctx_->GetTransaction());
      }
    }

    update_count++;
  }

  // Return the count as a single integer tuple
  std::vector<Value> values{ValueFactory::GetIntegerValue(update_count)};
  *tuple = Tuple{values, &GetOutputSchema()};
  is_done_ = true;
  return true;
}

}  // namespace bustub
