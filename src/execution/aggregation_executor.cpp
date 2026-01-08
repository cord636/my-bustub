//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// aggregation_executor.cpp
//
// Identification: src/execution/aggregation_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#include <memory>
#include <vector>

#include "execution/executors/aggregation_executor.h"

namespace bustub {

AggregationExecutor::AggregationExecutor(ExecutorContext *exec_ctx, const AggregationPlanNode *plan,
                                         std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx),
      plan_(plan),
      child_executor_(std::move(child_executor)),
      aht_(plan->GetAggregates(), plan->GetAggregateTypes()),
      aht_iterator_(aht_.Begin()) {}

void AggregationExecutor::Init() {
  // Clear the hash table for re-execution
  aht_.Clear();

  // Initialize the child executor
  child_executor_->Init();

  // Build the aggregation hash table - this is a pipeline breaker
  Tuple tuple;
  RID rid;
  while (child_executor_->Next(&tuple, &rid)) {
    auto agg_key = MakeAggregateKey(&tuple);
    auto agg_val = MakeAggregateValue(&tuple);
    aht_.InsertCombine(agg_key, agg_val);
  }

  // Reset the iterator to the beginning of the hash table
  aht_iterator_ = aht_.Begin();

  // Handle empty table case
  is_empty_ = (aht_iterator_ == aht_.End());
  empty_emitted_ = false;
}

auto AggregationExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  // Handle empty table case with no GROUP BY
  if (is_empty_ && plan_->GetGroupBys().empty()) {
    if (empty_emitted_) {
      return false;
    }
    // Return initial aggregate values for empty table without GROUP BY
    // COUNT(*) should return 0, other aggregates should return NULL
    auto initial_val = aht_.GenerateInitialAggregateValue();
    std::vector<Value> values;
    for (const auto &val : initial_val.aggregates_) {
      values.push_back(val);
    }
    *tuple = Tuple(values, &GetOutputSchema());
    empty_emitted_ = true;
    return true;
  }

  // Normal case: iterate over hash table entries
  if (aht_iterator_ == aht_.End()) {
    return false;
  }

  // Build the output tuple: group by values + aggregate values
  std::vector<Value> values;

  // Add group by values
  for (const auto &key : aht_iterator_.Key().group_bys_) {
    values.push_back(key);
  }

  // Add aggregate values
  for (const auto &val : aht_iterator_.Val().aggregates_) {
    values.push_back(val);
  }

  *tuple = Tuple(values, &GetOutputSchema());
  ++aht_iterator_;
  return true;
}

auto AggregationExecutor::GetChildExecutor() const -> const AbstractExecutor * { return child_executor_.get(); }

}  // namespace bustub
