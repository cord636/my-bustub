//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// transaction_manager.cpp
//
// Identification: src/concurrency/transaction_manager.cpp
//
// Copyright (c) 2015-2019, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "concurrency/transaction_manager.h"

#include <memory>
#include <mutex>  // NOLINT
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

#include "catalog/catalog.h"
#include "catalog/column.h"
#include "catalog/schema.h"
#include "common/config.h"
#include "common/exception.h"
#include "common/macros.h"
#include "concurrency/transaction.h"
#include "execution/execution_common.h"
#include "storage/table/table_heap.h"
#include "storage/table/tuple.h"
#include "type/type_id.h"
#include "type/value.h"
#include "type/value_factory.h"

namespace bustub {

auto TransactionManager::Begin(IsolationLevel isolation_level) -> Transaction * {
  std::unique_lock<std::shared_mutex> l(txn_map_mutex_);
  auto txn_id = next_txn_id_++;
  auto txn = std::make_unique<Transaction>(txn_id, isolation_level);
  auto *txn_ref = txn.get();
  txn_map_.insert(std::make_pair(txn_id, std::move(txn)));

  // Set the read timestamp to the latest commit timestamp
  txn_ref->read_ts_ = last_commit_ts_.load();

  running_txns_.AddTxn(txn_ref->read_ts_);
  return txn_ref;
}

auto TransactionManager::VerifyTxn(Transaction *txn) -> bool { return true; }

auto TransactionManager::Commit(Transaction *txn) -> bool {
  std::unique_lock<std::mutex> commit_lck(commit_mutex_);

  // Acquire commit ts - use load() + 1 because Begin needs to see the latest committed timestamp
  timestamp_t commit_ts = last_commit_ts_.load() + 1;

  if (txn->state_ != TransactionState::RUNNING) {
    throw Exception("txn not in running state");
  }

  if (txn->GetIsolationLevel() == IsolationLevel::SERIALIZABLE) {
    if (!VerifyTxn(txn)) {
      commit_lck.unlock();
      Abort(txn);
      return false;
    }
  }

  // Iterate through every tuple that has been modified by this transaction
  // and set the timestamp of the base tuples to the commit timestamp
  for (const auto &[table_oid, rids] : txn->GetWriteSets()) {
    auto table_info = catalog_->GetTable(table_oid);
    for (const auto &rid : rids) {
      auto meta = table_info->table_->GetTupleMeta(rid);
      // Only update if this tuple was modified by this transaction
      if (meta.ts_ == txn->GetTransactionTempTs()) {
        meta.ts_ = commit_ts;
        table_info->table_->UpdateTupleMeta(meta, rid);
      }
    }
  }

  std::unique_lock<std::shared_mutex> lck(txn_map_mutex_);

  // Set commit timestamp
  txn->commit_ts_ = commit_ts;

  // Update last committed timestamp
  last_commit_ts_.store(commit_ts);

  txn->state_ = TransactionState::COMMITTED;
  running_txns_.UpdateCommitTs(txn->commit_ts_);
  running_txns_.RemoveTxn(txn->read_ts_);

  return true;
}

void TransactionManager::Abort(Transaction *txn) {
  if (txn->state_ != TransactionState::RUNNING && txn->state_ != TransactionState::TAINTED) {
    throw Exception("txn not in running / tainted state");
  }

  // TODO(fall2023): Implement the abort logic!

  std::unique_lock<std::shared_mutex> lck(txn_map_mutex_);
  txn->state_ = TransactionState::ABORTED;
  running_txns_.RemoveTxn(txn->read_ts_);
}

void TransactionManager::GarbageCollection() {
  // Get the watermark - the lowest read timestamp in the system
  timestamp_t watermark = GetWatermark();

  // Set to track which transactions have accessible undo logs
  std::unordered_set<txn_id_t> txns_with_accessible_logs;

  // Traverse all tables in the catalog
  auto table_names = catalog_->GetTableNames();
  for (const auto &table_name : table_names) {
    auto table_info = catalog_->GetTable(table_name);
    auto table_heap = table_info->table_.get();

    // Traverse all tuples in the table heap
    auto iter = table_heap->MakeIterator();
    while (!iter.IsEnd()) {
      auto rid = iter.GetRID();
      auto [meta, tuple] = iter.GetTuple();
      ++iter;

      // If base tuple's timestamp <= watermark, no need to traverse version chain
      // because the base tuple itself is visible to the watermark transaction
      if (meta.ts_ <= watermark) {
        continue;
      }

      // Get the undo link for this tuple
      auto undo_link = GetUndoLink(rid);

      // Traverse the version chain
      // All undo logs in the chain until (and including) the first one with ts <= watermark are accessible
      while (undo_link.has_value() && undo_link->IsValid()) {
        auto undo_log_opt = GetUndoLogOptional(*undo_link);
        if (!undo_log_opt.has_value()) {
          break;
        }

        auto &undo_log = *undo_log_opt;

        // This undo log is accessible (it's in the chain before we reach ts <= watermark)
        txns_with_accessible_logs.insert(undo_link->prev_txn_);

        // If this undo log has ts <= watermark, it's the last accessible one in this chain
        if (undo_log.ts_ <= watermark) {
          break;
        }

        // Continue to the next undo log in the chain
        undo_link = undo_log.prev_version_;
      }
    }
  }

  // Now remove transactions that:
  // 1. Are committed or aborted
  // 2. Do not have any accessible undo logs
  std::vector<txn_id_t> txns_to_remove;

  {
    std::shared_lock<std::shared_mutex> lck(txn_map_mutex_);
    for (const auto &[txn_id, txn] : txn_map_) {
      // Only consider committed or aborted transactions
      if (txn->GetTransactionState() == TransactionState::COMMITTED ||
          txn->GetTransactionState() == TransactionState::ABORTED) {
        // If this transaction doesn't have any accessible undo logs, mark for removal
        if (txns_with_accessible_logs.find(txn_id) == txns_with_accessible_logs.end()) {
          txns_to_remove.push_back(txn_id);
        }
      }
    }
  }

  // Remove the transactions
  {
    std::unique_lock<std::shared_mutex> lck(txn_map_mutex_);
    for (auto txn_id : txns_to_remove) {
      txn_map_.erase(txn_id);
    }
  }
}

}  // namespace bustub
