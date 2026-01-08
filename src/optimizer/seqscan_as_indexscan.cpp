#include <memory>
#include <vector>
#include "execution/expressions/column_value_expression.h"
#include "execution/expressions/comparison_expression.h"
#include "execution/expressions/constant_value_expression.h"
#include "execution/expressions/logic_expression.h"
#include "execution/plans/index_scan_plan.h"
#include "execution/plans/seq_scan_plan.h"
#include "optimizer/optimizer.h"

namespace bustub {

/**
 * Helper function to extract equality conditions from an expression.
 * Returns a vector of (column_idx, constant_value) pairs for equality conditions.
 */
auto ExtractEqualityConditions(const AbstractExpressionRef &expr, uint32_t &column_idx,
                               std::vector<AbstractExpressionRef> &pred_keys) -> bool {
  // Handle OR expression (multiple point lookups)
  if (const auto *logic_expr = dynamic_cast<const LogicExpression *>(expr.get())) {
    if (logic_expr->logic_type_ == LogicType::Or) {
      // For OR, extract conditions from both sides
      std::vector<AbstractExpressionRef> left_keys;
      std::vector<AbstractExpressionRef> right_keys;
      uint32_t left_col_idx = UINT32_MAX;
      uint32_t right_col_idx = UINT32_MAX;

      bool left_ok = ExtractEqualityConditions(logic_expr->GetChildAt(0), left_col_idx, left_keys);
      bool right_ok = ExtractEqualityConditions(logic_expr->GetChildAt(1), right_col_idx, right_keys);

      // Both sides must succeed and use the same column
      if (left_ok && right_ok && left_col_idx == right_col_idx) {
        column_idx = left_col_idx;
        for (auto &key : left_keys) {
          pred_keys.push_back(key);
        }
        for (auto &key : right_keys) {
          pred_keys.push_back(key);
        }
        return true;
      }
      return false;
    }
    // AND expressions - we don't convert these to index scan
    return false;
  }

  // Handle equality comparison
  if (const auto *comp_expr = dynamic_cast<const ComparisonExpression *>(expr.get())) {
    if (comp_expr->comp_type_ != ComparisonType::Equal) {
      return false;
    }

    const auto *left = comp_expr->GetChildAt(0).get();
    const auto *right = comp_expr->GetChildAt(1).get();

    const ColumnValueExpression *col_expr = nullptr;
    const ConstantValueExpression *const_expr = nullptr;

    // Try column = constant
    if (const auto *left_col = dynamic_cast<const ColumnValueExpression *>(left)) {
      if (const auto *right_const = dynamic_cast<const ConstantValueExpression *>(right)) {
        col_expr = left_col;
        const_expr = right_const;
      }
    }

    // Try constant = column
    if (col_expr == nullptr) {
      if (const auto *left_const = dynamic_cast<const ConstantValueExpression *>(left)) {
        if (const auto *right_col = dynamic_cast<const ColumnValueExpression *>(right)) {
          col_expr = right_col;
          const_expr = left_const;
        }
      }
    }

    if (col_expr != nullptr && const_expr != nullptr) {
      column_idx = col_expr->GetColIdx();
      pred_keys.push_back(std::make_shared<ConstantValueExpression>(const_expr->val_));
      return true;
    }
  }

  return false;
}

auto Optimizer::OptimizeSeqScanAsIndexScan(const bustub::AbstractPlanNodeRef &plan) -> AbstractPlanNodeRef {
  // First, recursively optimize children
  std::vector<AbstractPlanNodeRef> children;
  for (const auto &child : plan->GetChildren()) {
    children.emplace_back(OptimizeSeqScanAsIndexScan(child));
  }

  auto optimized_plan = plan->CloneWithChildren(std::move(children));

  // Only optimize SeqScan nodes
  if (optimized_plan->GetType() != PlanType::SeqScan) {
    return optimized_plan;
  }

  const auto &seq_scan_plan = dynamic_cast<const SeqScanPlanNode &>(*optimized_plan);

  // Need a filter predicate to optimize
  if (seq_scan_plan.filter_predicate_ == nullptr) {
    return optimized_plan;
  }

  // Try to extract equality conditions
  uint32_t column_idx = UINT32_MAX;
  std::vector<AbstractExpressionRef> pred_keys;

  if (!ExtractEqualityConditions(seq_scan_plan.filter_predicate_, column_idx, pred_keys)) {
    return optimized_plan;
  }

  // Check if there's an index on this column
  auto index_info = MatchIndex(seq_scan_plan.table_name_, column_idx);
  if (!index_info.has_value()) {
    return optimized_plan;
  }

  auto [index_oid, index_name] = index_info.value();

  // Create IndexScanPlanNode
  return std::make_shared<IndexScanPlanNode>(seq_scan_plan.output_schema_, seq_scan_plan.table_oid_, index_oid,
                                             seq_scan_plan.filter_predicate_, std::move(pred_keys));
}

}  // namespace bustub
