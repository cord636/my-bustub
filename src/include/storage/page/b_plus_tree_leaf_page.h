//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/page/b_plus_tree_leaf_page.h
//
// Copyright (c) 2018-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "storage/page/b_plus_tree_page.h"

namespace bustub {

#define B_PLUS_TREE_LEAF_PAGE_TYPE BPlusTreeLeafPage<KeyType, ValueType, KeyComparator>
#define LEAF_PAGE_HEADER_SIZE 16
#define LEAF_PAGE_SLOT_CNT ((BUSTUB_PAGE_SIZE - LEAF_PAGE_HEADER_SIZE) / (sizeof(KeyType) + sizeof(ValueType)))

/**
 * Store indexed key and record id (record id = page id combined with slot id,
 * see `include/common/rid.h` for detailed implementation) together within leaf
 * page. Only support unique key.
 *
 * Leaf page format (keys are stored in order):
 *  ---------
 * | HEADER |
 *  ---------
 *  ---------------------------------
 * | KEY(1) | KEY(2) | ... | KEY(n) |
 *  ---------------------------------
 *  ---------------------------------
 * | RID(1) | RID(2) | ... | RID(n) |
 *  ---------------------------------
 *
 *  Header format (size in byte, 16 bytes in total):
 *  -----------------------------------------------
 * | PageType (4) | CurrentSize (4) | MaxSize (4) |
 *  -----------------------------------------------
 *  -----------------
 * | NextPageId (4) |
 *  -----------------
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTreeLeafPage : public BPlusTreePage {
 public:
  // Delete all constructor / destructor to ensure memory safety
  BPlusTreeLeafPage() = delete;
  BPlusTreeLeafPage(const BPlusTreeLeafPage &other) = delete;

  /**
   * After creating a new leaf page from buffer pool, must call initialize
   * method to set default values
   * @param max_size Max size of the leaf node
   */
  void Init(int max_size = LEAF_PAGE_SLOT_CNT);

  // Helper methods
  auto GetNextPageId() const -> page_id_t;
  void SetNextPageId(page_id_t next_page_id);
  auto KeyAt(int index) const -> KeyType;

  /**
   * @brief For test only return a string representing all keys in
   * this leaf page formatted as "(key1,key2,key3,...)"
   *
   * @return The string representation of all keys in the current internal page
   */
  auto ToString() const -> std::string {
    std::string kstr = "(";
    bool first = true;

    for (int i = 0; i < GetSize(); i++) {
      KeyType key = KeyAt(i);
      if (first) {
        first = false;
      } else {
        kstr.append(",");
      }

      kstr.append(std::to_string(key.ToString()));
    }
    kstr.append(")");

    return kstr;
  }

 private:
  page_id_t next_page_id_;
  // Array members for page data.
  KeyType key_array_[LEAF_PAGE_SLOT_CNT];
  ValueType rid_array_[LEAF_PAGE_SLOT_CNT];
  // (Fall 2024) Feel free to add more fields and helper functions below if needed

 public:
  /**
   * @brief Get the value (RID) at the given index
   */
  auto ValueAt(int index) const -> ValueType { return rid_array_[index]; }

  /**
   * @brief Set the key at the given index
   */
  void SetKeyAt(int index, const KeyType &key) { key_array_[index] = key; }

  /**
   * @brief Set the value at the given index
   */
  void SetValueAt(int index, const ValueType &value) { rid_array_[index] = value; }

  /**
   * @brief Binary search to find the index of a key
   * @return The index of the key, or the index where the key should be inserted
   */
  auto KeyIndex(const KeyType &key, const KeyComparator &comparator) const -> int {
    int left = 0;
    int right = GetSize();
    while (left < right) {
      int mid = left + (right - left) / 2;
      if (comparator(key_array_[mid], key) < 0) {
        left = mid + 1;
      } else {
        right = mid;
      }
    }
    return left;
  }

  /**
   * @brief Lookup the value associated with the given key
   * @return true if key exists, false otherwise
   */
  auto Lookup(const KeyType &key, ValueType *value, const KeyComparator &comparator) const -> bool {
    int index = KeyIndex(key, comparator);
    if (index < GetSize() && comparator(key_array_[index], key) == 0) {
      *value = rid_array_[index];
      return true;
    }
    return false;
  }

  /**
   * @brief Insert a key-value pair into the leaf page at the given index
   */
  void InsertAt(int index, const KeyType &key, const ValueType &value) {
    for (int i = GetSize(); i > index; --i) {
      key_array_[i] = key_array_[i - 1];
      rid_array_[i] = rid_array_[i - 1];
    }
    key_array_[index] = key;
    rid_array_[index] = value;
    ChangeSizeBy(1);
  }

  /**
   * @brief Insert a key-value pair into the leaf page in sorted order
   * @return true if inserted successfully, false if key already exists
   */
  auto Insert(const KeyType &key, const ValueType &value, const KeyComparator &comparator) -> bool {
    int index = KeyIndex(key, comparator);
    // Check for duplicate key
    if (index < GetSize() && comparator(key_array_[index], key) == 0) {
      return false;
    }
    InsertAt(index, key, value);
    return true;
  }

  /**
   * @brief Remove the key-value pair at the given index
   */
  void RemoveAt(int index) {
    for (int i = index; i < GetSize() - 1; ++i) {
      key_array_[i] = key_array_[i + 1];
      rid_array_[i] = rid_array_[i + 1];
    }
    ChangeSizeBy(-1);
  }

  /**
   * @brief Remove a key from the leaf page
   * @return true if removed successfully, false if key doesn't exist
   */
  auto Remove(const KeyType &key, const KeyComparator &comparator) -> bool {
    int index = KeyIndex(key, comparator);
    if (index >= GetSize() || comparator(key_array_[index], key) != 0) {
      return false;
    }
    RemoveAt(index);
    return true;
  }

  /**
   * @brief Move half of the key-value pairs to a new page (for split)
   */
  void MoveHalfTo(BPlusTreeLeafPage *recipient) {
    int start = GetSize() / 2;
    int count = GetSize() - start;
    for (int i = 0; i < count; ++i) {
      recipient->key_array_[i] = key_array_[start + i];
      recipient->rid_array_[i] = rid_array_[start + i];
    }
    recipient->SetSize(count);
    SetSize(start);
  }

  /**
   * @brief Move all key-value pairs to the end of another page (for merge)
   */
  void MoveAllTo(BPlusTreeLeafPage *recipient) {
    int start = recipient->GetSize();
    for (int i = 0; i < GetSize(); ++i) {
      recipient->key_array_[start + i] = key_array_[i];
      recipient->rid_array_[start + i] = rid_array_[i];
    }
    recipient->ChangeSizeBy(GetSize());
    SetSize(0);
  }

  /**
   * @brief Move the first key-value pair to the end of another page (redistribute)
   */
  void MoveFirstToEndOf(BPlusTreeLeafPage *recipient) {
    int end_index = recipient->GetSize();
    recipient->key_array_[end_index] = key_array_[0];
    recipient->rid_array_[end_index] = rid_array_[0];
    recipient->ChangeSizeBy(1);
    RemoveAt(0);
  }

  /**
   * @brief Move the last key-value pair to the front of another page (redistribute)
   */
  void MoveLastToFrontOf(BPlusTreeLeafPage *recipient) {
    int last_index = GetSize() - 1;
    recipient->InsertAt(0, key_array_[last_index], rid_array_[last_index]);
    ChangeSizeBy(-1);
  }

  /**
   * @brief Get key-value pair at index (for iterator)
   */
  auto GetItem(int index) const -> std::pair<const KeyType &, const ValueType &> {
    return {key_array_[index], rid_array_[index]};
  }
};

}  // namespace bustub
