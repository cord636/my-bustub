//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/page/b_plus_tree_internal_page.h
//
// Copyright (c) 2018-2024, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <queue>
#include <string>

#include "storage/page/b_plus_tree_page.h"

namespace bustub {

#define B_PLUS_TREE_INTERNAL_PAGE_TYPE BPlusTreeInternalPage<KeyType, ValueType, KeyComparator>
#define INTERNAL_PAGE_HEADER_SIZE 12
#define INTERNAL_PAGE_SLOT_CNT \
  ((BUSTUB_PAGE_SIZE - INTERNAL_PAGE_HEADER_SIZE) / ((int)(sizeof(KeyType) + sizeof(ValueType))))  // NOLINT

/**
 * Store `n` indexed keys and `n + 1` child pointers (page_id) within internal page.
 * Pointer PAGE_ID(i) points to a subtree in which all keys K satisfy:
 * K(i) <= K < K(i+1).
 * NOTE: Since the number of keys does not equal to number of child pointers,
 * the first key in key_array_ always remains invalid. That is to say, any search / lookup
 * should ignore the first key.
 *
 * Internal page format (keys are stored in increasing order):
 *  ---------
 * | HEADER |
 *  ---------
 *  ------------------------------------------
 * | KEY(1)(INVALID) | KEY(2) | ... | KEY(n) |
 *  ------------------------------------------
 *  ---------------------------------------------
 * | PAGE_ID(1) | PAGE_ID(2) | ... | PAGE_ID(n) |
 *  ---------------------------------------------
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTreeInternalPage : public BPlusTreePage {
 public:
  // Delete all constructor / destructor to ensure memory safety
  BPlusTreeInternalPage() = delete;
  BPlusTreeInternalPage(const BPlusTreeInternalPage &other) = delete;

  /**
   * Writes the necessary header information to a newly created page, must be called after
   * the creation of a new page to make a valid `BPlusTreeInternalPage`
   * @param max_size Maximal size of the page
   */
  void Init(int max_size = INTERNAL_PAGE_SLOT_CNT);

  /**
   * @param index The index of the key to get. Index must be non-zero.
   * @return Key at index
   */
  auto KeyAt(int index) const -> KeyType;

  /**
   * @param index The index of the key to set. Index must be non-zero.
   * @param key The new value for key
   */
  void SetKeyAt(int index, const KeyType &key);

  /**
   * @param value The value to search for
   * @return The index that corresponds to the specified value
   */
  auto ValueIndex(const ValueType &value) const -> int;

  /**
   * @param index The index to search for
   * @return The value at the index
   */
  auto ValueAt(int index) const -> ValueType;

  /**
   * @brief For test only, return a string representing all keys in
   * this internal page, formatted as "(key1,key2,key3,...)"
   *
   * @return The string representation of all keys in the current internal page
   */
  auto ToString() const -> std::string {
    std::string kstr = "(";
    bool first = true;

    // First key of internal page is always invalid
    for (int i = 1; i < GetSize(); i++) {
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
  // Array members for page data.
  KeyType key_array_[INTERNAL_PAGE_SLOT_CNT];
  ValueType page_id_array_[INTERNAL_PAGE_SLOT_CNT];
  // (Fall 2024) Feel free to add more fields and helper functions below if needed

 public:
  /**
   * @brief Set the value at the given index
   * @param index The index to set
   * @param value The value to set
   */
  void SetValueAt(int index, const ValueType &value) { page_id_array_[index] = value; }

  /**
   * @brief Binary search to find the child page that may contain the given key
   * @param key The key to search for
   * @param comparator The comparator to use
   * @return The index of the child page pointer
   */
  auto Lookup(const KeyType &key, const KeyComparator &comparator) const -> int {
    // Binary search in keys[1..size-1] to find the first key > input key
    // Return the index of the child pointer
    int left = 1;
    int right = GetSize();
    while (left < right) {
      int mid = left + (right - left) / 2;
      if (comparator(key_array_[mid], key) <= 0) {
        left = mid + 1;
      } else {
        right = mid;
      }
    }
    return left - 1;
  }

  /**
   * @brief Insert a new key-value pair at the given index (shift elements right)
   */
  void InsertAt(int index, const KeyType &key, const ValueType &value) {
    for (int i = GetSize(); i > index; --i) {
      key_array_[i] = key_array_[i - 1];
      page_id_array_[i] = page_id_array_[i - 1];
    }
    key_array_[index] = key;
    page_id_array_[index] = value;
    ChangeSizeBy(1);
  }

  /**
   * @brief Remove the key-value pair at the given index (shift elements left)
   */
  void RemoveAt(int index) {
    for (int i = index; i < GetSize() - 1; ++i) {
      key_array_[i] = key_array_[i + 1];
      page_id_array_[i] = page_id_array_[i + 1];
    }
    ChangeSizeBy(-1);
  }

  /**
   * @brief Insert a key-value pair into the internal page in sorted order
   */
  void Insert(const KeyType &key, const ValueType &value, const KeyComparator &comparator) {
    // Binary search for insertion position (start from index 1)
    int left = 1;
    int right = GetSize();
    while (left < right) {
      int mid = left + (right - left) / 2;
      if (comparator(key_array_[mid], key) < 0) {
        left = mid + 1;
      } else {
        right = mid;
      }
    }
    InsertAt(left, key, value);
  }

  /**
   * @brief Move half of the key-value pairs to a new page (for split)
   * Note: The first key of the recipient (at index 0) will be the push-up key
   * @param recipient The new page to move data to
   */
  void MoveHalfTo(BPlusTreeInternalPage *recipient) {
    int start = GetSize() / 2;
    int count = GetSize() - start;
    // Copy from current page to recipient
    // The key at 'start' will become the push-up key, stored at index 0 of recipient
    for (int i = 0; i < count; ++i) {
      recipient->key_array_[i] = key_array_[start + i];
      recipient->page_id_array_[i] = page_id_array_[start + i];
    }
    recipient->SetSize(count);
    SetSize(start);
  }

  /**
   * @brief Move all key-value pairs to the end of another page (for merge)
   */
  void MoveAllTo(BPlusTreeInternalPage *recipient, const KeyType &middle_key) {
    int start = recipient->GetSize();
    // Set the first key (which was invalid) to the middle key from parent
    recipient->key_array_[start] = middle_key;
    recipient->page_id_array_[start] = page_id_array_[0];
    for (int i = 1; i < GetSize(); ++i) {
      recipient->key_array_[start + i] = key_array_[i];
      recipient->page_id_array_[start + i] = page_id_array_[i];
    }
    recipient->ChangeSizeBy(GetSize());
    SetSize(0);
  }

  /**
   * @brief Move the first key-value pair to the end of another page (redistribute)
   */
  void MoveFirstToEndOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key) {
    int end_index = recipient->GetSize();
    recipient->key_array_[end_index] = middle_key;
    recipient->page_id_array_[end_index] = page_id_array_[0];
    recipient->ChangeSizeBy(1);
    RemoveAt(0);
  }

  /**
   * @brief Move the last key-value pair to the front of another page (redistribute)
   * When redistributing from left sibling to right node:
   * - The sibling's last child pointer goes to node's first child (page_id_array_[0])
   * - The middle_key from parent goes to node's key_array_[1] (becomes new first valid key)
   * - Sibling's last key will be returned to caller to update parent's separator
   */
  void MoveLastToFrontOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key) {
    int last_index = GetSize() - 1;
    // Shift all elements in recipient to the right
    for (int i = recipient->GetSize(); i > 0; --i) {
      recipient->key_array_[i] = recipient->key_array_[i - 1];
      recipient->page_id_array_[i] = recipient->page_id_array_[i - 1];
    }
    // The old parent separator becomes the first valid key in recipient (index 1)
    recipient->key_array_[1] = middle_key;
    // The sibling's last child becomes recipient's first child
    recipient->page_id_array_[0] = page_id_array_[last_index];
    recipient->ChangeSizeBy(1);
    // Remove the last entry from this page (decrease size, key at last_index is no longer valid)
    ChangeSizeBy(-1);
  }
};

}  // namespace bustub
