//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// limit_executor.cpp
//
// Identification: src/execution/limit_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/executors/limit_executor.h"

namespace bustub {

LimitExecutor::LimitExecutor(ExecutorContext *exec_ctx, const LimitPlanNode *plan,
                             std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void LimitExecutor::Init() {
  // Initialize the child executor
  child_executor_->Init();
  // Reset the emitted count
  emitted_count_ = 0;
}

auto LimitExecutor::Next(Tuple *tuple, RID *rid) -> bool {
  // Check if we've already emitted enough tuples
  if (emitted_count_ >= plan_->GetLimit()) {
    return false;
  }

  // Get the next tuple from the child
  if (child_executor_->Next(tuple, rid)) {
    emitted_count_++;
    return true;
  }

  return false;
}

}  // namespace bustub
