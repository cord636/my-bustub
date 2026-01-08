//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// nested_index_join_executor.cpp
//
// Identification: src/execution/nested_index_join_executor.cpp
//
// Copyright (c) 2015-19, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/nested_index_join_executor.h"
#include "type/value_factory.h"

namespace bustub {

NestIndexJoinExecutor::NestIndexJoinExecutor(ExecutorContext *exec_ctx, const NestedIndexJoinPlanNode *plan,
                                             std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {
  if (!(plan->GetJoinType() == JoinType::LEFT || plan->GetJoinType() == JoinType::INNER)) {
    // Note for 2023 Spring: You ONLY need to implement left join and inner join.
    throw bustub::NotImplementedException(fmt::format("join type {} not supported", plan->GetJoinType()));
  }
}

void NestIndexJoinExecutor::Init() {
  // Initialize the child executor
  child_executor_->Init();

  // Get the inner table and index info
  inner_table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetInnerTableOid());
  index_info_ = exec_ctx_->GetCatalog()->GetIndex(plan_->GetIndexOid());

  // Cast to BPlusTreeIndex
  tree_ = dynamic_cast<BPlusTreeIndexForTwoIntegerColumn *>(index_info_->index_.get());
}

auto NestIndexJoinExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  const auto &outer_schema = child_executor_->GetOutputSchema();
  const auto &inner_schema = plan_->InnerTableSchema();

  Tuple outer_tuple;
  RID outer_rid;

  while (child_executor_->Next(&outer_tuple, &outer_rid)) {
    // Evaluate the key predicate to get the index key from the outer tuple
    auto key_value = plan_->KeyPredicate()->Evaluate(&outer_tuple, outer_schema);

    // Construct the key tuple for index lookup
    std::vector<Value> key_values{key_value};
    Tuple key_tuple(key_values, &index_info_->key_schema_);

    // Perform index lookup
    std::vector<RID> result_rids;
    tree_->ScanKey(key_tuple, &result_rids, exec_ctx_->GetTransaction());

    if (!result_rids.empty()) {
      // Found a match - get the inner tuple
      auto inner_rid = result_rids[0];
      auto [meta, inner_tuple] = inner_table_info_->table_->GetTuple(inner_rid);

      // Skip deleted tuples
      if (!meta.is_deleted_) {
        // Build output tuple: outer tuple columns + inner tuple columns
        std::vector<Value> values;
        values.reserve(GetOutputSchema().GetColumnCount());

        // Add values from outer tuple
        for (uint32_t i = 0; i < outer_schema.GetColumnCount(); i++) {
          values.push_back(outer_tuple.GetValue(&outer_schema, i));
        }

        // Add values from inner tuple
        for (uint32_t i = 0; i < inner_schema.GetColumnCount(); i++) {
          values.push_back(inner_tuple.GetValue(&inner_schema, i));
        }

        *tuple = Tuple(values, &GetOutputSchema());
        return true;
      }
    }

    // No match found for this outer tuple
    // For LEFT JOIN, emit outer tuple with NULLs
    if (plan_->GetJoinType() == JoinType::LEFT) {
      std::vector<Value> values;
      values.reserve(GetOutputSchema().GetColumnCount());

      // Add values from outer tuple
      for (uint32_t i = 0; i < outer_schema.GetColumnCount(); i++) {
        values.push_back(outer_tuple.GetValue(&outer_schema, i));
      }

      // Add NULL values for inner tuple
      for (uint32_t i = 0; i < inner_schema.GetColumnCount(); i++) {
        values.push_back(ValueFactory::GetNullValueByType(inner_schema.GetColumn(i).GetType()));
      }

      *tuple = Tuple(values, &GetOutputSchema());
      return true;
    }

    // For INNER JOIN, continue to next outer tuple
  }

  return false;
}

}  // namespace bustub
