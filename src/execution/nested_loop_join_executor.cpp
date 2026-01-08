//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// nested_loop_join_executor.cpp
//
// Identification: src/execution/nested_loop_join_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/nested_loop_join_executor.h"
#include "binder/table_ref/bound_join_ref.h"
#include "common/exception.h"
#include "type/value_factory.h"

namespace bustub {

NestedLoopJoinExecutor::NestedLoopJoinExecutor(ExecutorContext *exec_ctx, const NestedLoopJoinPlanNode *plan,
                                               std::unique_ptr<AbstractExecutor> &&left_executor,
                                               std::unique_ptr<AbstractExecutor> &&right_executor)
    : AbstractExecutor(exec_ctx),
      plan_(plan),
      left_executor_(std::move(left_executor)),
      right_executor_(std::move(right_executor)) {
  if (!(plan->GetJoinType() == JoinType::LEFT || plan->GetJoinType() == JoinType::INNER)) {
    // Note for 2023 Fall: You ONLY need to implement left join and inner join.
    throw bustub::NotImplementedException(fmt::format("join type {} not supported", plan->GetJoinType()));
  }
}

void NestedLoopJoinExecutor::Init() {
  // Initialize both child executors
  left_executor_->Init();
  right_executor_->Init();

  // Reset state
  has_left_tuple_ = false;
  left_matched_ = false;
}

auto NestedLoopJoinExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  auto left_schema = left_executor_->GetOutputSchema();
  auto right_schema = right_executor_->GetOutputSchema();

  while (true) {
    // Get next left tuple if we don't have one
    if (!has_left_tuple_) {
      if (!left_executor_->Next(&left_tuple_, &left_rid_)) {
        return false;  // No more left tuples
      }
      has_left_tuple_ = true;
      left_matched_ = false;
      // Reset right executor for new left tuple
      right_executor_->Init();
    }

    // Try to find a matching right tuple
    Tuple right_tuple;
    RID right_rid;
    while (right_executor_->Next(&right_tuple, &right_rid)) {
      // Evaluate the join predicate
      auto value = plan_->Predicate()->EvaluateJoin(&left_tuple_, left_schema, &right_tuple, right_schema);

      if (!value.IsNull() && value.GetAs<bool>()) {
        // Match found - build output tuple
        std::vector<Value> values;
        values.reserve(GetOutputSchema().GetColumnCount());

        // Add values from left tuple
        for (uint32_t i = 0; i < left_schema.GetColumnCount(); i++) {
          values.push_back(left_tuple_.GetValue(&left_schema, i));
        }

        // Add values from right tuple
        for (uint32_t i = 0; i < right_schema.GetColumnCount(); i++) {
          values.push_back(right_tuple.GetValue(&right_schema, i));
        }

        *tuple = Tuple(values, &GetOutputSchema());
        left_matched_ = true;
        return true;
      }
    }

    // No more right tuples for this left tuple
    // For LEFT JOIN, emit left tuple with NULLs if no match was found
    if (plan_->GetJoinType() == JoinType::LEFT && !left_matched_) {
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
      has_left_tuple_ = false;  // Move to next left tuple
      return true;
    }

    // Move to next left tuple
    has_left_tuple_ = false;
  }
}

}  // namespace bustub
