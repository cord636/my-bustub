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

#include "common/exception.h"
#include "concurrency/transaction_manager.h"
#include "execution/execution_common.h"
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

  auto txn = exec_ctx_->GetTransaction();
  auto txn_mgr = exec_ctx_->GetTransactionManager();

  // Helper lambda to check write-write conflict and set tainted if needed
  auto txn_temp_ts = txn->GetTransactionTempTs();
  auto read_ts = txn->GetReadTs();
  auto check_conflict = [txn_temp_ts, read_ts, txn](const TupleMeta &meta, const Tuple & /*tuple*/, RID /*rid*/,
                            std::optional<UndoLink> /*undo_link*/) -> bool {
    if (meta.ts_ >= TXN_START_ID && meta.ts_ != txn_temp_ts) {
      txn->SetTainted();
      return false;
    }
    if (meta.ts_ < TXN_START_ID && meta.ts_ > read_ts) {
      txn->SetTainted();
      return false;
    }
    return true;
  };

  int32_t delete_count = 0;
  Tuple child_tuple;
  RID child_rid;

  // Pull tuples from child executor and delete them
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    // Use atomic GetTupleAndUndoLink to get consistent state
    auto [meta, current_tuple, undo_link] = GetTupleAndUndoLink(txn_mgr, table_info_->table_.get(), child_rid);

    // Check for write-write conflict
    if (meta.ts_ >= TXN_START_ID && meta.ts_ != txn->GetTransactionTempTs()) {
      txn->SetTainted();
      throw ExecutionException("Write-write conflict: tuple is being modified by another transaction");
    }

    if (meta.ts_ < TXN_START_ID && meta.ts_ > txn->GetReadTs()) {
      txn->SetTainted();
      throw ExecutionException("Write-write conflict: tuple has been modified after our read timestamp");
    }

    bool is_self_modification = (meta.ts_ == txn->GetTransactionTempTs());

    if (is_self_modification) {
      // Self modification - check if there's an existing undo log
      if (undo_link.has_value() && undo_link->IsValid() && undo_link->prev_txn_ == txn->GetTransactionId()) {
        // Update existing undo log
        auto old_log = txn->GetUndoLog(undo_link->prev_log_idx_);
        auto updated_log = GenerateUpdatedUndoLog(&table_info_->schema_, &current_tuple, nullptr, old_log);
        txn->ModifyUndoLog(undo_link->prev_log_idx_, updated_log);
      }
      // Use atomic update to mark as deleted
      bool success = UpdateTupleAndUndoLink(txn_mgr, child_rid, undo_link, table_info_->table_.get(), txn,
                                            TupleMeta{txn->GetTransactionTempTs(), true}, current_tuple, check_conflict);
      if (!success) {
        txn->SetTainted();
        throw ExecutionException("Write-write conflict detected during atomic delete");
      }
    } else {
      // First modification by this transaction
      UndoLink prev_link = undo_link.has_value() ? *undo_link : UndoLink{};
      auto undo_log = GenerateNewUndoLog(&table_info_->schema_, &current_tuple, nullptr, meta.ts_, prev_link);

      // Append undo log to transaction
      auto new_undo_link = txn->AppendUndoLog(undo_log);

      // Use atomic update
      bool success =
          UpdateTupleAndUndoLink(txn_mgr, child_rid, new_undo_link, table_info_->table_.get(), txn,
                                 TupleMeta{txn->GetTransactionTempTs(), true}, current_tuple, check_conflict);
      if (!success) {
        txn->SetTainted();
        throw ExecutionException("Write-write conflict detected during atomic delete");
      }

      // Add to write set
      txn->AppendWriteSet(plan_->GetTableOid(), child_rid);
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
