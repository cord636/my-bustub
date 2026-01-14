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

#include "common/exception.h"
#include "concurrency/transaction_manager.h"
#include "execution/execution_common.h"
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

  auto txn = exec_ctx_->GetTransaction();
  auto txn_mgr = exec_ctx_->GetTransactionManager();
  auto catalog = exec_ctx_->GetCatalog();

  // Get primary key index if exists
  std::shared_ptr<IndexInfo> pk_index = nullptr;
  auto indexes = catalog->GetTableIndexes(table_info_->name_);
  for (const auto &idx : indexes) {
    if (idx->is_primary_key_) {
      pk_index = idx;
      break;
    }
  }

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

  int32_t insert_count = 0;
  Tuple child_tuple;
  RID child_rid;

  // Pull tuples from child executor and insert them
  while (child_executor_->Next(&child_tuple, &child_rid)) {
    // If there's a primary key index, check for uniqueness
    if (pk_index != nullptr) {
      // Generate the key tuple
      auto key_tuple = child_tuple.KeyFromTuple(table_info_->schema_, pk_index->key_schema_,
                                                pk_index->index_->GetKeyAttrs());

      // Check if key already exists in index
      std::vector<RID> result_rids;
      pk_index->index_->ScanKey(key_tuple, &result_rids, txn);

      if (!result_rids.empty()) {
        // Key exists in index - check if it's a deleted tuple that we can reuse
        auto existing_rid = result_rids[0];
        auto [meta, existing_tuple, undo_link] =
            GetTupleAndUndoLink(txn_mgr, table_info_->table_.get(), existing_rid);

        // Check for write-write conflict
        if (meta.ts_ >= TXN_START_ID && meta.ts_ != txn->GetTransactionTempTs()) {
          // Another uncommitted transaction is modifying this tuple
          txn->SetTainted();
          throw ExecutionException("Write-write conflict: tuple is being modified by another transaction");
        }

        if (meta.ts_ < TXN_START_ID && meta.ts_ > txn->GetReadTs()) {
          // A committed transaction modified this after our read timestamp
          txn->SetTainted();
          throw ExecutionException("Write-write conflict: tuple has been modified after our read timestamp");
        }

        // Check if it's self-modification
        bool is_self_modification = (meta.ts_ == txn->GetTransactionTempTs());

        if (!meta.is_deleted_) {
          // Tuple exists and is not deleted - unique constraint violation
          txn->SetTainted();
          throw ExecutionException("Unique constraint violation: primary key already exists");
        }

        // It's a deleted tuple - we can insert by updating the deleted tuple
        if (is_self_modification) {
          // Self modification - check if there's an existing undo log
          if (undo_link.has_value() && undo_link->IsValid() && undo_link->prev_txn_ == txn->GetTransactionId()) {
            auto old_log = txn->GetUndoLog(undo_link->prev_log_idx_);
            auto updated_log =
                GenerateUpdatedUndoLog(&table_info_->schema_, &child_tuple, &child_tuple, old_log);
            txn->ModifyUndoLog(undo_link->prev_log_idx_, updated_log);
          }
          // Use atomic update to un-delete it
          bool success =
              UpdateTupleAndUndoLink(txn_mgr, existing_rid, undo_link, table_info_->table_.get(), txn,
                                     TupleMeta{txn->GetTransactionTempTs(), false}, child_tuple, check_conflict);
          if (!success) {
            txn->SetTainted();
            throw ExecutionException("Write-write conflict during insert into deleted tuple");
          }
        } else {
          // First modification by this transaction
          UndoLink prev_link = undo_link.has_value() ? *undo_link : UndoLink{};
          auto undo_log = GenerateNewUndoLog(&table_info_->schema_, nullptr, &child_tuple, meta.ts_, prev_link);

          // Append undo log to transaction
          auto new_undo_link = txn->AppendUndoLog(undo_log);

          // Use atomic update
          bool success =
              UpdateTupleAndUndoLink(txn_mgr, existing_rid, new_undo_link, table_info_->table_.get(), txn,
                                     TupleMeta{txn->GetTransactionTempTs(), false}, child_tuple, check_conflict);
          if (!success) {
            txn->SetTainted();
            throw ExecutionException("Write-write conflict during insert into deleted tuple");
          }

          // Add to write set
          txn->AppendWriteSet(plan_->GetTableOid(), existing_rid);
        }

        insert_count++;
        continue;
      }
    }

    // No existing entry in index or no primary key index
    // Insert tuple into table heap with transaction's temporary timestamp
    TupleMeta meta{txn->GetTransactionTempTs(), false};
    auto new_rid_opt = table_info_->table_->InsertTuple(meta, child_tuple);

    if (new_rid_opt.has_value()) {
      auto new_rid = new_rid_opt.value();

      // If there's a primary key index, insert into it
      if (pk_index != nullptr) {
        auto key_tuple = child_tuple.KeyFromTuple(table_info_->schema_, pk_index->key_schema_,
                                                  pk_index->index_->GetKeyAttrs());
        // Try to insert into index
        bool insert_success = pk_index->index_->InsertEntry(key_tuple, new_rid, txn);

        if (!insert_success) {
          // Another transaction inserted the same key between our check and insert
          // This is a unique constraint violation due to concurrent insert
          txn->SetTainted();
          throw ExecutionException("Unique constraint violation: concurrent insert detected");
        }
      }

      // Add the RID to the transaction's write set
      txn->AppendWriteSet(plan_->GetTableOid(), new_rid);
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
