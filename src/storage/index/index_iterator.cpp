/**
 * index_iterator.cpp
 */
#include <cassert>

#include "storage/index/index_iterator.h"

namespace bustub {

/*
 * NOTE: you can change the destructor/constructor method here
 * set your own input parameters
 */
INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator() = default;

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(BufferPoolManager *bpm, page_id_t page_id, int index)
    : bpm_(bpm), page_id_(page_id), index_(index) {
  if (page_id_ != INVALID_PAGE_ID) {
    guard_ = bpm_->ReadPage(page_id_);
  }
}

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::~IndexIterator() = default;  // NOLINT

INDEX_TEMPLATE_ARGUMENTS
INDEXITERATOR_TYPE::IndexIterator(IndexIterator &&other) noexcept
    : bpm_(other.bpm_), page_id_(other.page_id_), index_(other.index_), guard_(std::move(other.guard_)) {
  other.bpm_ = nullptr;
  other.page_id_ = INVALID_PAGE_ID;
  other.index_ = 0;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator=(IndexIterator &&other) noexcept -> IndexIterator & {
  if (this != &other) {
    bpm_ = other.bpm_;
    page_id_ = other.page_id_;
    index_ = other.index_;
    guard_ = std::move(other.guard_);
    other.bpm_ = nullptr;
    other.page_id_ = INVALID_PAGE_ID;
    other.index_ = 0;
  }
  return *this;
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::IsEnd() -> bool { return page_id_ == INVALID_PAGE_ID; }

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator*() -> std::pair<const KeyType &, const ValueType &> {
  auto leaf_page = guard_.As<LeafPage>();
  return leaf_page->GetItem(index_);
}

INDEX_TEMPLATE_ARGUMENTS
auto INDEXITERATOR_TYPE::operator++() -> INDEXITERATOR_TYPE & {
  auto leaf_page = guard_.As<LeafPage>();
  index_++;

  if (index_ >= leaf_page->GetSize()) {
    // Move to next leaf page
    page_id_t next_page_id = leaf_page->GetNextPageId();
    guard_.Drop();

    if (next_page_id == INVALID_PAGE_ID) {
      page_id_ = INVALID_PAGE_ID;
      index_ = 0;
    } else {
      page_id_ = next_page_id;
      index_ = 0;
      guard_ = bpm_->ReadPage(page_id_);
    }
  }

  return *this;
}

template class IndexIterator<GenericKey<4>, RID, GenericComparator<4>>;

template class IndexIterator<GenericKey<8>, RID, GenericComparator<8>>;

template class IndexIterator<GenericKey<16>, RID, GenericComparator<16>>;

template class IndexIterator<GenericKey<32>, RID, GenericComparator<32>>;

template class IndexIterator<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
