//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// insert_executor.cpp
//
// Identification: src/execution/insert_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <memory>

#include "execution/executors/insert_executor.h"
#include "type/value_factory.h"

namespace bustub {

InsertExecutor::InsertExecutor(ExecutorContext *exec_ctx, const InsertPlanNode *plan,
                               std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void InsertExecutor::Init() {
  // Get table info from catalog
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetTableOid());
  // Initialize the child executor
  child_executor_->Init();
  // Reset the done flag
  is_done_ = false;
}

auto InsertExecutor::Next([[maybe_unused]] Tuple *tuple, RID *rid) -> bool {
  if (is_done_) {
    return false;
  }

  // Get all indexes for this table
  auto indexes = exec_ctx_->GetCatalog()->GetTableIndexes(table_info_->name_);

  int32_t insert_count = 0;
  Tuple child_tuple;
  RID child_rid;

  // Pull tuples from child executor and insert them
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    // Insert tuple into table heap
    TupleMeta meta{0, false};
    auto new_rid = table_info_->table_->InsertTuple(meta, child_tuple);

    if (new_rid.has_value()) {
      // Update all indexes
      for (auto &index_info : indexes) {
        auto key = child_tuple.KeyFromTuple(table_info_->schema_, index_info->key_schema_,
                                            index_info->index_->GetKeyAttrs());
        index_info->index_->InsertEntry(key, new_rid.value(), exec_ctx_->GetTransaction());
      }
      insert_count++;
    }
  }

  // Return the count as a single integer tuple
  std::vector<Value> values{ValueFactory::GetIntegerValue(insert_count)};
  *tuple = Tuple{values, &GetOutputSchema()};
  is_done_ = true;
  return true;
}

}  // namespace bustub
