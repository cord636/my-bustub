//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// execution_common.cpp
//
// Identification: src/execution/execution_common.cpp
//
// Copyright (c) 2024-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "execution/execution_common.h"

#include "catalog/catalog.h"
#include "common/macros.h"
#include "concurrency/transaction_manager.h"
#include "fmt/core.h"
#include "storage/table/table_heap.h"

namespace bustub {

TupleComparator::TupleComparator(std::vector<OrderBy> order_bys) : order_bys_(std::move(order_bys)) {}

auto TupleComparator::operator()(const SortEntry &entry_a, const SortEntry &entry_b) const -> bool {
  const auto &key_a = entry_a.first;
  const auto &key_b = entry_b.first;

  for (size_t i = 0; i < order_bys_.size(); i++) {
    const auto &[order_by_type, expr] = order_bys_[i];
    const auto &val_a = key_a[i];
    const auto &val_b = key_b[i];

    if (val_a.CompareEquals(val_b) == CmpBool::CmpTrue) {
      continue;
    }

    // Check if val_a < val_b
    bool less_than = (val_a.CompareLessThan(val_b) == CmpBool::CmpTrue);

    // For ASC (default), we want a < b to return true
    // For DESC, we want a > b to return true (so a < b returns false)
    if (order_by_type == OrderByType::DESC) {
      return !less_than;
    }
    // OrderByType::ASC, DEFAULT, or INVALID all treated as ascending
    return less_than;
  }

  // All keys are equal
  return false;
}

auto GenerateSortKey(const Tuple &tuple, const std::vector<OrderBy> &order_bys, const Schema &schema) -> SortKey {
  SortKey key;
  key.reserve(order_bys.size());
  for (const auto &[order_by_type, expr] : order_bys) {
    key.push_back(expr->Evaluate(&tuple, schema));
  }
  return key;
}

/**
 * Above are all you need for P3.
 * You can ignore the remaining part of this file until P4.
 */

/**
 * @brief Reconstruct a tuple by applying the provided undo logs from the base tuple. All logs in the undo_logs are
 * applied regardless of the timestamp
 *
 * @param schema The schema of the base tuple and the returned tuple.
 * @param base_tuple The base tuple to start the reconstruction from.
 * @param base_meta The metadata of the base tuple.
 * @param undo_logs The list of undo logs to apply during the reconstruction, the front is applied first.
 * @return An optional tuple that represents the reconstructed tuple. If the tuple is deleted as the result, returns
 * std::nullopt.
 */
auto ReconstructTuple(const Schema *schema, const Tuple &base_tuple, const TupleMeta &base_meta,
                      const std::vector<UndoLog> &undo_logs) -> std::optional<Tuple> {
  // If no undo logs to apply, return the base tuple based on its metadata
  if (undo_logs.empty()) {
    if (base_meta.is_deleted_) {
      return std::nullopt;
    }
    return base_tuple;
  }

  // Start with the base tuple values
  std::vector<Value> values;
  uint32_t col_count = schema->GetColumnCount();
  values.reserve(col_count);

  // Extract all values from base tuple
  for (uint32_t i = 0; i < col_count; i++) {
    values.push_back(base_tuple.GetValue(schema, i));
  }

  // Current deletion state starts from base_meta
  bool is_deleted = base_meta.is_deleted_;

  // Apply undo logs in order (front first, going backwards in time)
  for (const auto &undo_log : undo_logs) {
    // Update deletion state
    is_deleted = undo_log.is_deleted_;

    // If not deleted, apply the modifications
    if (!is_deleted) {
      // Build partial schema to extract values from undo log tuple
      std::vector<uint32_t> modified_indices;
      for (uint32_t i = 0; i < col_count; i++) {
        if (undo_log.modified_fields_[i]) {
          modified_indices.push_back(i);
        }
      }

      // Extract values from undo log's partial tuple and apply them
      uint32_t undo_col_idx = 0;
      Schema partial_schema = Schema::CopySchema(schema, modified_indices);
      for (uint32_t i = 0; i < col_count; i++) {
        if (undo_log.modified_fields_[i]) {
          values[i] = undo_log.tuple_.GetValue(&partial_schema, undo_col_idx++);
        }
      }
    }
  }

  // If final state is deleted, return nullopt
  if (is_deleted) {
    return std::nullopt;
  }

  // Construct and return the reconstructed tuple
  return Tuple{values, schema};
}

/**
 * @brief Collects the undo logs sufficient to reconstruct the tuple w.r.t. the txn.
 *
 * @param rid The RID of the tuple.
 * @param base_meta The metadata of the base tuple.
 * @param base_tuple The base tuple.
 * @param undo_link The undo link to the latest undo log.
 * @param txn The transaction.
 * @param txn_mgr The transaction manager.
 * @return An optional vector of undo logs to pass to ReconstructTuple(). std::nullopt if the tuple did not exist at the
 * time.
 */
auto CollectUndoLogs(RID rid, const TupleMeta &base_meta, const Tuple &base_tuple, std::optional<UndoLink> undo_link,
                     Transaction *txn, TransactionManager *txn_mgr) -> std::optional<std::vector<UndoLog>> {
  timestamp_t read_ts = txn->GetReadTs();
  timestamp_t base_ts = base_meta.ts_;

  // Case 1: The base tuple is visible to the current transaction (timestamp <= read_ts)
  // This includes the case where the current transaction modified the tuple itself
  if (base_ts <= read_ts) {
    // Base tuple is the version we want, no undo needed
    return std::vector<UndoLog>{};
  }

  // Case 3: The tuple has been modified by the current transaction (temp timestamp matches)
  if (base_ts == txn->GetTransactionTempTs()) {
    // We are reading our own modification, return the base tuple
    return std::vector<UndoLog>{};
  }

  // Case 2: Base tuple is newer than read_ts or modified by another uncommitted txn
  // Need to traverse the version chain to find the correct version
  std::vector<UndoLog> undo_logs;

  while (undo_link.has_value() && undo_link->IsValid()) {
    auto undo_log_opt = txn_mgr->GetUndoLogOptional(*undo_link);
    if (!undo_log_opt.has_value()) {
      // Undo log doesn't exist (possibly garbage collected or invalid)
      break;
    }

    UndoLog undo_log = *undo_log_opt;
    undo_logs.push_back(undo_log);

    // Check if we've reached a version that is visible to the current transaction
    if (undo_log.ts_ <= read_ts) {
      // Found the version we need
      return undo_logs;
    }

    // Move to the next undo log in the chain
    undo_link = undo_log.prev_version_;
  }

  // If we get here, we've traversed the entire version chain
  // and didn't find a version visible to the transaction.
  // This means the tuple did not exist at the transaction's read timestamp.
  return std::nullopt;
}

/**
 * @brief Generates a new undo log as the transaction tries to modify this tuple at the first time.
 *
 * @param schema The schema of the table.
 * @param base_tuple The base tuple before the update, the one retrieved from the table heap. nullptr if the tuple is
 * deleted.
 * @param target_tuple The target tuple after the update. nullptr if this is a deletion.
 * @param ts The timestamp of the base tuple.
 * @param prev_version The undo link to the latest undo log of this tuple.
 * @return The generated undo log.
 */
auto GenerateNewUndoLog(const Schema *schema, const Tuple *base_tuple, const Tuple *target_tuple, timestamp_t ts,
                        UndoLink prev_version) -> UndoLog {
  UndoLog undo_log;
  undo_log.ts_ = ts;
  undo_log.prev_version_ = prev_version;

  uint32_t col_count = schema->GetColumnCount();

  // Case 1: Insert (base_tuple is nullptr) - undo should mark as deleted
  if (base_tuple == nullptr) {
    undo_log.is_deleted_ = true;
    undo_log.modified_fields_.resize(col_count, false);
    undo_log.tuple_ = Tuple{};
    return undo_log;
  }

  // Case 2: Delete (target_tuple is nullptr) - store entire base tuple
  if (target_tuple == nullptr) {
    undo_log.is_deleted_ = false;
    undo_log.modified_fields_.resize(col_count, true);
    // Store all values from base_tuple
    std::vector<Value> values;
    for (uint32_t i = 0; i < col_count; i++) {
      values.push_back(base_tuple->GetValue(schema, i));
    }
    undo_log.tuple_ = Tuple{values, schema};
    return undo_log;
  }

  // Case 3: Update - store only modified fields
  undo_log.is_deleted_ = false;
  undo_log.modified_fields_.resize(col_count, false);

  std::vector<uint32_t> modified_indices;
  std::vector<Value> modified_values;

  for (uint32_t i = 0; i < col_count; i++) {
    auto base_val = base_tuple->GetValue(schema, i);
    auto target_val = target_tuple->GetValue(schema, i);

    // Check if the value changed
    if (!base_val.CompareExactlyEquals(target_val)) {
      undo_log.modified_fields_[i] = true;
      modified_indices.push_back(i);
      modified_values.push_back(base_val);
    }
  }

  // Create partial tuple with only modified values
  if (!modified_indices.empty()) {
    Schema partial_schema = Schema::CopySchema(schema, modified_indices);
    undo_log.tuple_ = Tuple{modified_values, &partial_schema};
  } else {
    undo_log.tuple_ = Tuple{};
  }

  return undo_log;
}

/**
 * @brief Generate the updated undo log to replace the old one, whereas the tuple is already modified by this txn once.
 *
 * @param schema The schema of the table.
 * @param base_tuple The base tuple before the update, the one retrieved from the table heap. nullptr if the tuple is
 * deleted.
 * @param target_tuple The target tuple after the update. nullptr if this is a deletion.
 * @param log The original undo log.
 * @return The updated undo log.
 */
auto GenerateUpdatedUndoLog(const Schema *schema, const Tuple *base_tuple, const Tuple *target_tuple,
                            const UndoLog &log) -> UndoLog {
  // The undo log should still restore to the ORIGINAL state (before any modifications by this txn)
  // IMPORTANT: Once a field is added to the undo log, it should NEVER be removed
  UndoLog updated_log;
  updated_log.ts_ = log.ts_;
  updated_log.prev_version_ = log.prev_version_;
  updated_log.is_deleted_ = log.is_deleted_;

  uint32_t col_count = schema->GetColumnCount();

  // If original undo log marks deletion (was an insert), keep it as deleted
  if (log.is_deleted_) {
    updated_log.modified_fields_.resize(col_count, false);
    updated_log.tuple_ = Tuple{};
    return updated_log;
  }

  // First, reconstruct the original values from the log
  std::vector<Value> original_values(col_count);

  // Build partial schema from original log
  std::vector<uint32_t> orig_modified_indices;
  for (uint32_t i = 0; i < col_count; i++) {
    if (log.modified_fields_[i]) {
      orig_modified_indices.push_back(i);
    }
  }

  Schema orig_partial_schema = Schema::CopySchema(schema, orig_modified_indices);
  uint32_t orig_idx = 0;
  for (uint32_t i = 0; i < col_count; i++) {
    if (log.modified_fields_[i]) {
      original_values[i] = log.tuple_.GetValue(&orig_partial_schema, orig_idx++);
    } else if (base_tuple != nullptr) {
      // Get from current base tuple (intermediate state)
      original_values[i] = base_tuple->GetValue(schema, i);
    }
  }

  // Now determine what fields need to be in the updated undo log
  // Key rule: never remove fields that were already in the undo log
  updated_log.modified_fields_.resize(col_count, false);
  std::vector<uint32_t> new_modified_indices;
  std::vector<Value> new_modified_values;

  if (target_tuple == nullptr) {
    // Delete operation - need to store all original values
    for (uint32_t i = 0; i < col_count; i++) {
      updated_log.modified_fields_[i] = true;
      new_modified_indices.push_back(i);
      new_modified_values.push_back(original_values[i]);
    }
  } else {
    // Update operation
    for (uint32_t i = 0; i < col_count; i++) {
      auto target_val = target_tuple->GetValue(schema, i);

      // Keep the field if it was already in the undo log OR if it differs from target
      if (log.modified_fields_[i] || !original_values[i].CompareExactlyEquals(target_val)) {
        updated_log.modified_fields_[i] = true;
        new_modified_indices.push_back(i);
        new_modified_values.push_back(original_values[i]);
      }
    }
  }

  // Create the tuple with the updated modified fields
  if (!new_modified_indices.empty()) {
    Schema new_partial_schema = Schema::CopySchema(schema, new_modified_indices);
    updated_log.tuple_ = Tuple{new_modified_values, &new_partial_schema};
  } else {
    updated_log.tuple_ = Tuple{};
  }

  return updated_log;
}

void TxnMgrDbg(const std::string &info, TransactionManager *txn_mgr, const TableInfo *table_info,
               TableHeap *table_heap) {
  // always use stderr for printing logs...
  fmt::println(stderr, "debug_hook: {}", info);

  // Traverse the table heap and print version chain for each tuple
  auto iter = table_heap->MakeIterator();
  const Schema &schema = table_info->schema_;

  while (!iter.IsEnd()) {
    auto rid = iter.GetRID();
    auto [meta, tuple] = iter.GetTuple();

    // Format timestamp - check if it's a temp txn timestamp or a commit timestamp
    std::string ts_str;
    if (meta.ts_ >= TXN_START_ID) {
      // Temporary transaction timestamp
      ts_str = fmt::format("txn{}", meta.ts_ - TXN_START_ID);
    } else {
      ts_str = fmt::format("{}", meta.ts_);
    }

    // Format tuple content
    std::string tuple_str = tuple.ToString(&schema);

    // Print base tuple info
    if (meta.is_deleted_) {
      fmt::println(stderr, "RID={}/{} ts={} <del marker> tuple={}", rid.GetPageId(), rid.GetSlotNum(), ts_str,
                   tuple_str);
    } else {
      fmt::println(stderr, "RID={}/{} ts={} tuple={}", rid.GetPageId(), rid.GetSlotNum(), ts_str, tuple_str);
    }

    // Get undo link and traverse version chain
    auto undo_link = txn_mgr->GetUndoLink(rid);
    while (undo_link.has_value() && undo_link->IsValid()) {
      auto undo_log_opt = txn_mgr->GetUndoLogOptional(*undo_link);
      if (!undo_log_opt.has_value()) {
        break;
      }
      auto &undo_log = *undo_log_opt;

      // Format txn id
      std::string txn_id_str = fmt::format("txn{}@{}", undo_link->prev_txn_ - TXN_START_ID, undo_link->prev_log_idx_);

      if (undo_log.is_deleted_) {
        // Deletion undo log
        fmt::println(stderr, "  {} <del> ts={}", txn_id_str, undo_log.ts_);
      } else {
        // Modification undo log - show which fields were modified
        std::string undo_tuple_str;
        uint32_t col_count = schema.GetColumnCount();

        // Build partial schema for modified fields
        std::vector<uint32_t> modified_indices;
        for (uint32_t i = 0; i < col_count; i++) {
          if (undo_log.modified_fields_[i]) {
            modified_indices.push_back(i);
          }
        }

        if (!modified_indices.empty()) {
          Schema partial_schema = Schema::CopySchema(&schema, modified_indices);

          // Build tuple string with _ for unmodified fields
          undo_tuple_str = "(";
          uint32_t partial_idx = 0;
          for (uint32_t i = 0; i < col_count; i++) {
            if (i > 0) {
              undo_tuple_str += ", ";
            }
            if (undo_log.modified_fields_[i]) {
              Value val = undo_log.tuple_.GetValue(&partial_schema, partial_idx++);
              undo_tuple_str += val.ToString();
            } else {
              undo_tuple_str += "_";
            }
          }
          undo_tuple_str += ")";
        } else {
          undo_tuple_str = "()";
        }

        fmt::println(stderr, "  {} {} ts={}", txn_id_str, undo_tuple_str, undo_log.ts_);
      }

      // Move to next undo log in the chain
      undo_link = undo_log.prev_version_;
    }

    ++iter;
  }
}

}  // namespace bustub
