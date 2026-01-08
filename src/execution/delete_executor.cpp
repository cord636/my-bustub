//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// delete_executor.cpp
//
// Identification: src/execution/delete_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include <memory>

#include "execution/executors/delete_executor.h"
#include "type/value_factory.h"

namespace bustub {

DeleteExecutor::DeleteExecutor(ExecutorContext *exec_ctx, const DeletePlanNode *plan,
                               std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void DeleteExecutor::Init() {
  // Get table info from catalog
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetTableOid());
  // Initialize the child executor
  child_executor_->Init();
  // Reset the done flag
  is_done_ = false;
}

auto DeleteExecutor::Next([[maybe_unused]] Tuple *tuple, RID *rid) -> bool {
  if (is_done_) {
    return false;
  }

  // Get all indexes for this table
  auto indexes = exec_ctx_->GetCatalog()->GetTableIndexes(table_info_->name_);

  int32_t delete_count = 0;
  Tuple child_tuple;
  RID child_rid;

  // Pull tuples from child executor and delete them
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    // Mark tuple as deleted by updating its metadata
    TupleMeta meta{0, true};
    table_info_->table_->UpdateTupleMeta(meta, child_rid);

    // Delete from all indexes
    for (auto &index_info : indexes) {
      auto key = child_tuple.KeyFromTuple(table_info_->schema_, index_info->key_schema_,
                                          index_info->index_->GetKeyAttrs());
      index_info->index_->DeleteEntry(key, child_rid, exec_ctx_->GetTransaction());
    }
    delete_count++;
  }

  // Return the count as a single integer tuple
  std::vector<Value> values{ValueFactory::GetIntegerValue(delete_count)};
  *tuple = Tuple{values, &GetOutputSchema()};
  is_done_ = true;
  return true;
}

}  // namespace bustub
