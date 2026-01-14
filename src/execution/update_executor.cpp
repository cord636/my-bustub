//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// update_executor.cpp
//
// Identification: src/execution/update_executor.cpp
//
// Copyright (c) 2015-2021, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#include <memory>
#include <vector>

#include "common/exception.h"
#include "concurrency/transaction_manager.h"
#include "execution/execution_common.h"
#include "execution/executors/update_executor.h"
#include "type/value_factory.h"

namespace bustub {

UpdateExecutor::UpdateExecutor(ExecutorContext *exec_ctx, const UpdatePlanNode *plan,
                               std::unique_ptr<AbstractExecutor> &&child_executor)
    : AbstractExecutor(exec_ctx), plan_(plan), child_executor_(std::move(child_executor)) {}

void UpdateExecutor::Init() {
  // Get table info from catalog
  table_info_ = exec_ctx_->GetCatalog()->GetTable(plan_->GetTableOid()).get();
  // Initialize the child executor
  child_executor_->Init();
  // Reset the done flag
  is_done_ = false;
}

// Helper function to check if primary key changed
static auto IsPrimaryKeyChanged(const Tuple &old_tuple, const Tuple &new_tuple, const Schema &schema,
                                const std::shared_ptr<IndexInfo> &pk_index) -> bool {
  if (pk_index == nullptr) {
    return false;
  }
  auto old_key = old_tuple.KeyFromTuple(schema, pk_index->key_schema_, pk_index->index_->GetKeyAttrs());
  auto new_key = new_tuple.KeyFromTuple(schema, pk_index->key_schema_, pk_index->index_->GetKeyAttrs());
  return !IsTupleContentEqual(old_key, new_key);
}

auto UpdateExecutor::Next([[maybe_unused]] Tuple *tuple, RID *rid) -> bool {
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

  // Pipeline breaker: first collect all tuples to update
  std::vector<std::pair<Tuple, RID>> tuples_to_update;
  Tuple child_tuple;
  RID child_rid;

  while (child_executor_->Next(&child_tuple, &child_rid)) {
    tuples_to_update.emplace_back(child_tuple, child_rid);
  }

  int32_t update_count = 0;

  // Separate updates into pk-changed and regular updates
  std::vector<std::tuple<Tuple, RID, Tuple>> pk_changed_updates;  // old_tuple, old_rid, new_tuple
  std::vector<std::tuple<Tuple, RID, Tuple>> regular_updates;     // old_tuple, old_rid, new_tuple

  // First pass: classify updates
  for (const auto &[old_tuple, old_rid] : tuples_to_update) {
    // Generate the new tuple values using target expressions
    std::vector<Value> values;
    values.reserve(plan_->target_expressions_.size());
    for (const auto &expr : plan_->target_expressions_) {
      values.push_back(expr->Evaluate(&old_tuple, child_executor_->GetOutputSchema()));
    }
    Tuple new_tuple(values, &table_info_->schema_);

    if (IsPrimaryKeyChanged(old_tuple, new_tuple, table_info_->schema_, pk_index)) {
      pk_changed_updates.emplace_back(old_tuple, old_rid, new_tuple);
    } else {
      regular_updates.emplace_back(old_tuple, old_rid, new_tuple);
    }
  }

  // Process regular updates (no PK change)
  for (const auto &[old_tuple, old_rid, new_tuple] : regular_updates) {
    // Use atomic GetTupleAndUndoLink to get consistent state
    auto [meta, current_tuple, undo_link] = GetTupleAndUndoLink(txn_mgr, table_info_->table_.get(), old_rid);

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

    // Check function verifies no other transaction has modified the tuple
    auto txn_temp_ts = txn->GetTransactionTempTs();
    auto read_ts = txn->GetReadTs();

    auto check_fn = [txn_temp_ts, read_ts, txn](const TupleMeta &check_meta, const Tuple & /*check_tuple*/,
                                                RID /*rid*/, std::optional<UndoLink> /*new_link*/) -> bool {
      // Check for write-write conflict with the current state
      if (check_meta.ts_ >= TXN_START_ID && check_meta.ts_ != txn_temp_ts) {
        txn->SetTainted();
        return false;
      }
      if (check_meta.ts_ < TXN_START_ID && check_meta.ts_ > read_ts) {
        txn->SetTainted();
        return false;
      }
      return true;
    };

    if (is_self_modification) {
      // For self-modification, first update the undo log, then update the table heap
      if (undo_link.has_value() && undo_link->IsValid() && undo_link->prev_txn_ == txn->GetTransactionId()) {
        auto old_log = txn->GetUndoLog(undo_link->prev_log_idx_);
        auto updated_log = GenerateUpdatedUndoLog(&table_info_->schema_, &current_tuple, &new_tuple, old_log);
        txn->ModifyUndoLog(undo_link->prev_log_idx_, updated_log);
      }
      bool success = UpdateTupleAndUndoLink(txn_mgr, old_rid, undo_link, table_info_->table_.get(), txn,
                                            TupleMeta{txn->GetTransactionTempTs(), false}, new_tuple,
                                            std::move(check_fn));
      if (!success) {
        throw ExecutionException("Write-write conflict detected during atomic update");
      }
    } else {
      UndoLink prev_link = undo_link.has_value() ? *undo_link : UndoLink{};
      auto undo_log = GenerateNewUndoLog(&table_info_->schema_, &current_tuple, &new_tuple, meta.ts_, prev_link);
      auto new_undo_link = txn->AppendUndoLog(undo_log);

      bool success =
          UpdateTupleAndUndoLink(txn_mgr, old_rid, new_undo_link, table_info_->table_.get(), txn,
                                 TupleMeta{txn->GetTransactionTempTs(), false}, new_tuple, std::move(check_fn));
      if (!success) {
        throw ExecutionException("Write-write conflict detected during atomic update");
      }
      txn->AppendWriteSet(plan_->GetTableOid(), old_rid);
    }
    update_count++;
  }

  // Process PK-changed updates: first delete all old tuples, then insert all new tuples
  // Step 1: Delete all old tuples
  for (const auto &[old_tuple, old_rid, new_tuple] : pk_changed_updates) {
    auto [meta, current_tuple, undo_link] = GetTupleAndUndoLink(txn_mgr, table_info_->table_.get(), old_rid);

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

    auto txn_temp_ts = txn->GetTransactionTempTs();
    auto read_ts = txn->GetReadTs();

    auto check_fn = [txn_temp_ts, read_ts, txn](const TupleMeta &check_meta, const Tuple & /*check_tuple*/,
                                                RID /*rid*/, std::optional<UndoLink> /*new_link*/) -> bool {
      if (check_meta.ts_ >= TXN_START_ID && check_meta.ts_ != txn_temp_ts) {
        txn->SetTainted();
        return false;
      }
      if (check_meta.ts_ < TXN_START_ID && check_meta.ts_ > read_ts) {
        txn->SetTainted();
        return false;
      }
      return true;
    };

    if (is_self_modification) {
      if (undo_link.has_value() && undo_link->IsValid() && undo_link->prev_txn_ == txn->GetTransactionId()) {
        auto old_log = txn->GetUndoLog(undo_link->prev_log_idx_);
        auto updated_log = GenerateUpdatedUndoLog(&table_info_->schema_, &current_tuple, nullptr, old_log);
        txn->ModifyUndoLog(undo_link->prev_log_idx_, updated_log);
      }
      bool success =
          UpdateTupleAndUndoLink(txn_mgr, old_rid, undo_link, table_info_->table_.get(), txn,
                                 TupleMeta{txn->GetTransactionTempTs(), true}, current_tuple, std::move(check_fn));
      if (!success) {
        throw ExecutionException("Write-write conflict detected during atomic delete");
      }
    } else {
      UndoLink prev_link = undo_link.has_value() ? *undo_link : UndoLink{};
      auto undo_log = GenerateNewUndoLog(&table_info_->schema_, &current_tuple, nullptr, meta.ts_, prev_link);
      auto new_undo_link = txn->AppendUndoLog(undo_log);

      bool success =
          UpdateTupleAndUndoLink(txn_mgr, old_rid, new_undo_link, table_info_->table_.get(), txn,
                                 TupleMeta{txn->GetTransactionTempTs(), true}, current_tuple, std::move(check_fn));
      if (!success) {
        throw ExecutionException("Write-write conflict detected during atomic delete");
      }
      txn->AppendWriteSet(plan_->GetTableOid(), old_rid);
    }
  }

  // Step 2: Insert all new tuples
  for (const auto &[old_tuple, old_rid, new_tuple] : pk_changed_updates) {
    auto new_key =
        new_tuple.KeyFromTuple(table_info_->schema_, pk_index->key_schema_, pk_index->index_->GetKeyAttrs());

    // Check if new key already exists
    std::vector<RID> result_rids;
    pk_index->index_->ScanKey(new_key, &result_rids, txn);

    if (!result_rids.empty()) {
      auto existing_rid = result_rids[0];

      auto [existing_meta, existing_tuple, existing_undo_link] =
          GetTupleAndUndoLink(txn_mgr, table_info_->table_.get(), existing_rid);

      if (existing_meta.ts_ >= TXN_START_ID && existing_meta.ts_ != txn->GetTransactionTempTs()) {
        txn->SetTainted();
        throw ExecutionException("Write-write conflict on insert target");
      }
      if (existing_meta.ts_ < TXN_START_ID && existing_meta.ts_ > txn->GetReadTs()) {
        txn->SetTainted();
        throw ExecutionException("Write-write conflict: tuple modified after read ts");
      }
      if (!existing_meta.is_deleted_) {
        txn->SetTainted();
        throw ExecutionException("Unique constraint violation: primary key already exists");
      }

      bool is_self_mod = (existing_meta.ts_ == txn->GetTransactionTempTs());

      auto txn_temp_ts = txn->GetTransactionTempTs();
      auto read_ts = txn->GetReadTs();

      auto check_fn = [txn_temp_ts, read_ts, txn](const TupleMeta &check_meta, const Tuple & /*check_tuple*/,
                                                  RID /*rid*/, std::optional<UndoLink> /*new_link*/) -> bool {
        if (check_meta.ts_ >= TXN_START_ID && check_meta.ts_ != txn_temp_ts) {
          txn->SetTainted();
          return false;
        }
        if (check_meta.ts_ < TXN_START_ID && check_meta.ts_ > read_ts) {
          txn->SetTainted();
          return false;
        }
        return true;
      };

      if (is_self_mod) {
        if (existing_undo_link.has_value() && existing_undo_link->IsValid() &&
            existing_undo_link->prev_txn_ == txn->GetTransactionId()) {
          auto old_log = txn->GetUndoLog(existing_undo_link->prev_log_idx_);
          auto updated_log = GenerateUpdatedUndoLog(&table_info_->schema_, &new_tuple, &new_tuple, old_log);
          txn->ModifyUndoLog(existing_undo_link->prev_log_idx_, updated_log);
        }
        bool success =
            UpdateTupleAndUndoLink(txn_mgr, existing_rid, existing_undo_link, table_info_->table_.get(), txn,
                                   TupleMeta{txn->GetTransactionTempTs(), false}, new_tuple, std::move(check_fn));
        if (!success) {
          throw ExecutionException("Write-write conflict detected during atomic insert");
        }
      } else {
        UndoLink prev_link = existing_undo_link.has_value() ? *existing_undo_link : UndoLink{};
        auto undo_log =
            GenerateNewUndoLog(&table_info_->schema_, nullptr, &new_tuple, existing_meta.ts_, prev_link);
        auto new_undo_link = txn->AppendUndoLog(undo_log);
        bool success =
            UpdateTupleAndUndoLink(txn_mgr, existing_rid, new_undo_link, table_info_->table_.get(), txn,
                                   TupleMeta{txn->GetTransactionTempTs(), false}, new_tuple, std::move(check_fn));
        if (!success) {
          throw ExecutionException("Write-write conflict detected during atomic insert");
        }
        txn->AppendWriteSet(plan_->GetTableOid(), existing_rid);
      }
    } else {
      TupleMeta new_meta{txn->GetTransactionTempTs(), false};
      auto new_rid_opt = table_info_->table_->InsertTuple(new_meta, new_tuple);

      if (new_rid_opt.has_value()) {
        auto new_rid = new_rid_opt.value();
        bool insert_success = pk_index->index_->InsertEntry(new_key, new_rid, txn);
        if (!insert_success) {
          txn->SetTainted();
          throw ExecutionException("Unique constraint violation: concurrent insert");
        }
        txn->AppendWriteSet(plan_->GetTableOid(), new_rid);
      }
    }
    update_count++;
  }

  // Return the count as a single integer tuple
  std::vector<Value> result_values{ValueFactory::GetIntegerValue(update_count)};
  *tuple = Tuple{result_values, &GetOutputSchema()};
  is_done_ = true;
  return true;
}

}  // namespace bustub
