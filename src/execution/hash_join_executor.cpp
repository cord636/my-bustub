//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// hash_join_executor.cpp
//
// Identification: src/execution/hash_join_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/hash_join_executor.h"
#include "type/value_factory.h"

namespace bustub {

HashJoinExecutor::HashJoinExecutor(ExecutorContext *exec_ctx, const HashJoinPlanNode *plan,
                                   std::unique_ptr<AbstractExecutor> &&left_child,
                                   std::unique_ptr<AbstractExecutor> &&right_child)
    : AbstractExecutor(exec_ctx),
      plan_(plan),
      left_executor_(std::move(left_child)),
      right_executor_(std::move(right_child)) {
  if (!(plan->GetJoinType() == JoinType::LEFT || plan->GetJoinType() == JoinType::INNER)) {
    // Note for Fall 2024: You ONLY need to implement left join and inner join.
    throw bustub::NotImplementedException(fmt::format("join type {} not supported", plan->GetJoinType()));
  }
}

void HashJoinExecutor::Init() {
  // Initialize both child executors
  left_executor_->Init();
  right_executor_->Init();

  // Clear the hash table
  ht_.clear();

  // Build phase: hash the right table
  Tuple right_tuple;
  RID right_rid;
  while (right_executor_->Next(&right_tuple, &right_rid)) {
    auto key = MakeRightJoinKey(&right_tuple);
    ht_[key].push_back(right_tuple);
  }

  // Reset state for probe phase
  has_left_tuple_ = false;
  current_matches_ = nullptr;
  match_idx_ = 0;
  left_matched_ = false;
}

auto HashJoinExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  const auto &left_schema = left_executor_->GetOutputSchema();
  const auto &right_schema = right_executor_->GetOutputSchema();

  while (true) {
    // If we have pending matches from the current left tuple
    if (current_matches_ != nullptr && match_idx_ < current_matches_->size()) {
      // Build output tuple
      std::vector<Value> values;
      values.reserve(GetOutputSchema().GetColumnCount());

      // Add values from left tuple
      for (uint32_t i = 0; i < left_schema.GetColumnCount(); i++) {
        values.push_back(left_tuple_.GetValue(&left_schema, i));
      }

      // Add values from right tuple
      const auto &right_tuple = (*current_matches_)[match_idx_++];
      for (uint32_t i = 0; i < right_schema.GetColumnCount(); i++) {
        values.push_back(right_tuple.GetValue(&right_schema, i));
      }

      *tuple = Tuple(values, &GetOutputSchema());
      left_matched_ = true;
      return true;
    }

    // No more matches for current left tuple
    // For LEFT JOIN, emit left tuple with NULLs if no match was found
    if (has_left_tuple_ && plan_->GetJoinType() == JoinType::LEFT && !left_matched_) {
      std::vector<Value> values;
      values.reserve(GetOutputSchema().GetColumnCount());

      // Add values from left tuple
      for (uint32_t i = 0; i < left_schema.GetColumnCount(); i++) {
        values.push_back(left_tuple_.GetValue(&left_schema, i));
      }

      // Add NULL values for right tuple
      for (uint32_t i = 0; i < right_schema.GetColumnCount(); i++) {
        values.push_back(ValueFactory::GetNullValueByType(right_schema.GetColumn(i).GetType()));
      }

      *tuple = Tuple(values, &GetOutputSchema());
      has_left_tuple_ = false;
      return true;
    }

    // Get next left tuple
    RID left_rid;
    if (!left_executor_->Next(&left_tuple_, &left_rid)) {
      return false;  // No more left tuples
    }
    has_left_tuple_ = true;
    left_matched_ = false;

    // Probe the hash table
    auto key = MakeLeftJoinKey(&left_tuple_);
    auto it = ht_.find(key);
    if (it != ht_.end()) {
      current_matches_ = &(it->second);
      match_idx_ = 0;
    } else {
      current_matches_ = nullptr;
      match_idx_ = 0;
    }
  }
}

}  // namespace bustub
