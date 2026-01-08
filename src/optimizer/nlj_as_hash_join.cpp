#include <algorithm>
#include <memory>
#include <vector>
#include "catalog/column.h"
#include "catalog/schema.h"
#include "common/exception.h"
#include "common/macros.h"
#include "execution/expressions/column_value_expression.h"
#include "execution/expressions/comparison_expression.h"
#include "execution/expressions/constant_value_expression.h"
#include "execution/expressions/logic_expression.h"
#include "execution/plans/abstract_plan.h"
#include "execution/plans/filter_plan.h"
#include "execution/plans/hash_join_plan.h"
#include "execution/plans/nested_loop_join_plan.h"
#include "execution/plans/projection_plan.h"
#include "optimizer/optimizer.h"
#include "type/type_id.h"

namespace bustub {

/**
 * Helper function to extract equi-join conditions from an expression.
 * Returns true if successful, and populates left_keys and right_keys.
 */
auto ExtractEquiJoinConditions(const AbstractExpressionRef &expr, std::vector<AbstractExpressionRef> &left_keys,
                               std::vector<AbstractExpressionRef> &right_keys) -> bool {
  // Handle AND expression (conjunction of conditions)
  if (const auto *logic_expr = dynamic_cast<const LogicExpression *>(expr.get())) {
    if (logic_expr->logic_type_ == LogicType::And) {
      // For AND, extract conditions from both sides
      return ExtractEquiJoinConditions(logic_expr->GetChildAt(0), left_keys, right_keys) &&
             ExtractEquiJoinConditions(logic_expr->GetChildAt(1), left_keys, right_keys);
    }
    // OR expressions cannot be converted to hash join
    return false;
  }

  // Handle equality comparison
  if (const auto *comp_expr = dynamic_cast<const ComparisonExpression *>(expr.get())) {
    if (comp_expr->comp_type_ != ComparisonType::Equal) {
      return false;
    }

    const auto *left = comp_expr->GetChildAt(0).get();
    const auto *right = comp_expr->GetChildAt(1).get();

    // Both sides must be column references
    const auto *left_col = dynamic_cast<const ColumnValueExpression *>(left);
    const auto *right_col = dynamic_cast<const ColumnValueExpression *>(right);

    if (left_col == nullptr || right_col == nullptr) {
      return false;
    }

    // Get tuple indices to determine which table each column belongs to
    auto left_tuple_idx = left_col->GetTupleIdx();
    auto right_tuple_idx = right_col->GetTupleIdx();

    // Both columns must be from different tables
    if (left_tuple_idx == right_tuple_idx) {
      return false;
    }

    // Create column value expressions with tuple_idx = 0 (for single table context)
    if (left_tuple_idx == 0 && right_tuple_idx == 1) {
      // left is from left table, right is from right table
      left_keys.push_back(std::make_shared<ColumnValueExpression>(0, left_col->GetColIdx(), left_col->GetReturnType()));
      right_keys.push_back(
          std::make_shared<ColumnValueExpression>(0, right_col->GetColIdx(), right_col->GetReturnType()));
    } else {
      // left is from right table, right is from left table - swap them
      left_keys.push_back(
          std::make_shared<ColumnValueExpression>(0, right_col->GetColIdx(), right_col->GetReturnType()));
      right_keys.push_back(
          std::make_shared<ColumnValueExpression>(0, left_col->GetColIdx(), left_col->GetReturnType()));
    }
    return true;
  }

  return false;
}

auto Optimizer::OptimizeNLJAsHashJoin(const AbstractPlanNodeRef &plan) -> AbstractPlanNodeRef {
  // First, recursively optimize children
  std::vector<AbstractPlanNodeRef> children;
  for (const auto &child : plan->GetChildren()) {
    children.emplace_back(OptimizeNLJAsHashJoin(child));
  }

  auto optimized_plan = plan->CloneWithChildren(std::move(children));

  // Only optimize NestedLoopJoin nodes
  if (optimized_plan->GetType() != PlanType::NestedLoopJoin) {
    return optimized_plan;
  }

  const auto &nlj_plan = dynamic_cast<const NestedLoopJoinPlanNode &>(*optimized_plan);

  // Try to extract equi-join conditions
  std::vector<AbstractExpressionRef> left_keys;
  std::vector<AbstractExpressionRef> right_keys;

  if (!ExtractEquiJoinConditions(nlj_plan.Predicate(), left_keys, right_keys)) {
    return optimized_plan;
  }

  // Successfully extracted equi-join conditions, create HashJoinPlanNode
  return std::make_shared<HashJoinPlanNode>(nlj_plan.output_schema_, nlj_plan.GetLeftPlan(), nlj_plan.GetRightPlan(),
                                            std::move(left_keys), std::move(right_keys), nlj_plan.GetJoinType());
}

}  // namespace bustub
