#include "storage/index/b_plus_tree.h"
#include "storage/index/b_plus_tree_debug.h"

namespace bustub {

INDEX_TEMPLATE_ARGUMENTS
BPLUSTREE_TYPE::BPlusTree(std::string name, page_id_t header_page_id, BufferPoolManager *buffer_pool_manager,
                          const KeyComparator &comparator, int leaf_max_size, int internal_max_size)
    : index_name_(std::move(name)),
      bpm_(buffer_pool_manager),
      comparator_(std::move(comparator)),
      leaf_max_size_(leaf_max_size),
      internal_max_size_(internal_max_size),
      header_page_id_(header_page_id) {
  WritePageGuard guard = bpm_->WritePage(header_page_id_);
  auto root_page = guard.AsMut<BPlusTreeHeaderPage>();
  root_page->root_page_id_ = INVALID_PAGE_ID;
}

/*
 * Helper function to decide whether current b+tree is empty
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IsEmpty() const -> bool {
  ReadPageGuard header_guard = bpm_->ReadPage(header_page_id_);
  auto header_page = header_guard.As<BPlusTreeHeaderPage>();
  return header_page->root_page_id_ == INVALID_PAGE_ID;
}

/*****************************************************************************
 * SEARCH
 *****************************************************************************/
/*
 * Return the only value that associated with input key
 * This method is used for point query
 * @return : true means key exists
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result) -> bool {
  // Declaration of context instance.
  Context ctx;

  // Get read guard on header page
  ReadPageGuard header_guard = bpm_->ReadPage(header_page_id_);
  auto header_page = header_guard.As<BPlusTreeHeaderPage>();
  ctx.root_page_id_ = header_page->root_page_id_;

  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return false;
  }

  // Traverse down the tree to find the leaf page using latch crabbing
  page_id_t current_page_id = ctx.root_page_id_;
  ReadPageGuard current_guard = bpm_->ReadPage(current_page_id);
  header_guard.Drop();  // Release header page after acquiring root

  while (true) {
    auto page = current_guard.As<BPlusTreePage>();

    if (page->IsLeafPage()) {
      auto leaf_page = current_guard.As<LeafPage>();
      ValueType value;
      if (leaf_page->Lookup(key, &value, comparator_)) {
        result->push_back(value);
        return true;
      }
      return false;
    }

    // Internal page - find the child page
    auto internal_page = current_guard.As<InternalPage>();
    int child_index = internal_page->Lookup(key, comparator_);
    page_id_t child_page_id = internal_page->ValueAt(child_index);

    // Acquire child lock before releasing parent lock (latch crabbing)
    ReadPageGuard child_guard = bpm_->ReadPage(child_page_id);
    current_guard = std::move(child_guard);
  }
}

/*****************************************************************************
 * INSERTION
 *****************************************************************************/
/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: since we only support unique key, if user try to insert duplicate
 * keys return false, otherwise return true.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value) -> bool {
  // Declaration of context instance.
  Context ctx;

  // Get write guard on header page
  ctx.header_page_ = bpm_->WritePage(header_page_id_);
  auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
  ctx.root_page_id_ = header_page->root_page_id_;

  // If tree is empty, create new root leaf page
  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    page_id_t new_page_id = bpm_->NewPage();
    WritePageGuard new_guard = bpm_->WritePage(new_page_id);
    auto new_leaf = new_guard.AsMut<LeafPage>();
    new_leaf->Init(leaf_max_size_);
    new_leaf->Insert(key, value, comparator_);
    header_page->root_page_id_ = new_page_id;
    return true;
  }

  // Traverse down to find the leaf page, keeping track of path
  page_id_t current_page_id = ctx.root_page_id_;

  while (true) {
    WritePageGuard guard = bpm_->WritePage(current_page_id);
    auto page = guard.AsMut<BPlusTreePage>();

    if (page->IsLeafPage()) {
      auto leaf_page = guard.AsMut<LeafPage>();

      // Check for duplicate key
      ValueType existing_value;
      if (leaf_page->Lookup(key, &existing_value, comparator_)) {
        return false;  // Duplicate key
      }

      // If leaf has room (won't overflow after insert), just insert
      if (leaf_page->GetSize() < leaf_max_size_) {
        leaf_page->Insert(key, value, comparator_);
        return true;
      }

      // Leaf is full, need to split
      // Create new leaf page first
      page_id_t new_page_id = bpm_->NewPage();
      WritePageGuard new_guard = bpm_->WritePage(new_page_id);
      auto new_leaf = new_guard.AsMut<LeafPage>();
      new_leaf->Init(leaf_max_size_);

      // Move half of the entries to the new page
      leaf_page->MoveHalfTo(new_leaf);

      // Now determine which page to insert the new key into
      // If key >= first key of new_leaf, insert into new_leaf; otherwise insert into leaf_page
      if (comparator_(key, new_leaf->KeyAt(0)) >= 0) {
        new_leaf->Insert(key, value, comparator_);
      } else {
        leaf_page->Insert(key, value, comparator_);
      }

      // Update sibling pointers
      new_leaf->SetNextPageId(leaf_page->GetNextPageId());
      leaf_page->SetNextPageId(new_page_id);

      // Get the first key of new leaf as the key to push up
      KeyType push_up_key = new_leaf->KeyAt(0);

      // Insert into parent
      InsertIntoParent(ctx, guard, push_up_key, new_guard);
      return true;
    }

    // Internal page - find the child
    auto internal_page = guard.AsMut<InternalPage>();
    int child_index = internal_page->Lookup(key, comparator_);
    page_id_t child_page_id = internal_page->ValueAt(child_index);

    // Check if current internal page is safe (won't split)
    // A node is safe for insertion if it won't need to split
    // Internal page is safe if size < max_size (after potential split from child, we insert one key)
    bool is_safe = internal_page->GetSize() < internal_max_size_;

    if (is_safe) {
      // Release all ancestors - but keep header if this is root
      // Once we determine a node is safe, we can release everything above it
      while (!ctx.write_set_.empty()) {
        ctx.write_set_.pop_front();
      }
      // Release header page only if this node is safe
      ctx.header_page_ = std::nullopt;
    }

    ctx.write_set_.push_back(std::move(guard));
    current_page_id = child_page_id;
  }
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::InsertIntoParent(Context &ctx, WritePageGuard &left_guard, const KeyType &key,
                                      WritePageGuard &right_guard) {
  page_id_t left_page_id = left_guard.GetPageId();
  page_id_t right_page_id = right_guard.GetPageId();

  // If the left page is root, create a new root
  if (ctx.IsRootPage(left_page_id)) {
    page_id_t new_root_id = bpm_->NewPage();
    WritePageGuard new_root_guard = bpm_->WritePage(new_root_id);
    auto new_root = new_root_guard.AsMut<InternalPage>();
    new_root->Init(internal_max_size_);

    new_root->SetValueAt(0, left_page_id);
    new_root->SetKeyAt(1, key);
    new_root->SetValueAt(1, right_page_id);
    new_root->SetSize(2);

    // Update header page
    auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
    header_page->root_page_id_ = new_root_id;
    ctx.root_page_id_ = new_root_id;
    return;
  }

  // Get parent page from write_set
  WritePageGuard parent_guard = std::move(ctx.write_set_.back());
  ctx.write_set_.pop_back();
  auto parent_page = parent_guard.AsMut<InternalPage>();

  // If parent is not full, just insert
  if (parent_page->GetSize() < internal_max_size_) {
    parent_page->Insert(key, right_page_id, comparator_);
    return;
  }

  // Parent is full, need to split
  // Create new internal page first
  page_id_t new_page_id = bpm_->NewPage();
  WritePageGuard new_guard = bpm_->WritePage(new_page_id);
  auto new_internal = new_guard.AsMut<InternalPage>();
  new_internal->Init(internal_max_size_);

  // Move half to new page
  parent_page->MoveHalfTo(new_internal);

  // The first key of new_internal becomes the push-up key
  KeyType push_up_key = new_internal->KeyAt(0);

  // Determine where to insert the new key
  // If key < push_up_key, insert into parent_page; otherwise insert into new_internal
  if (comparator_(key, push_up_key) < 0) {
    parent_page->Insert(key, right_page_id, comparator_);
  } else {
    new_internal->Insert(key, right_page_id, comparator_);
  }

  // Recursively insert into grandparent
  InsertIntoParent(ctx, parent_guard, push_up_key, new_guard);
}

/*****************************************************************************
 * REMOVE
 *****************************************************************************/
/*
 * Delete key & value pair associated with input key
 * If current tree is empty, return immediately.
 * If not, User needs to first find the right leaf page as deletion target, then
 * delete entry from leaf page. Remember to deal with redistribute or merge if
 * necessary.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Remove(const KeyType &key) {
  // Declaration of context instance.
  Context ctx;

  // Get write guard on header page
  ctx.header_page_ = bpm_->WritePage(header_page_id_);
  ctx.root_page_id_ = ctx.header_page_->As<BPlusTreeHeaderPage>()->root_page_id_;

  if (ctx.root_page_id_ == INVALID_PAGE_ID) {
    return;  // Tree is empty
  }

  // Traverse down to find the leaf page
  page_id_t current_page_id = ctx.root_page_id_;

  while (true) {
    WritePageGuard guard = bpm_->WritePage(current_page_id);
    auto page = guard.AsMut<BPlusTreePage>();

    if (page->IsLeafPage()) {
      auto leaf_page = guard.AsMut<LeafPage>();

      // Try to remove the key
      if (!leaf_page->Remove(key, comparator_)) {
        return;  // Key not found
      }


      // Check if leaf is now underfull
      if (ctx.IsRootPage(current_page_id)) {
        // Root leaf
        if (leaf_page->GetSize() == 0) {
    
          // Tree becomes empty
          // Need to ensure we have header page lock
          if (!ctx.header_page_.has_value()) {
            ctx.header_page_ = bpm_->WritePage(header_page_id_);
          }
          auto header_page_ptr = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
          header_page_ptr->root_page_id_ = INVALID_PAGE_ID;
          bpm_->DeletePage(current_page_id);
        }
        return;
      }

      if (leaf_page->GetSize() >= leaf_page->GetMinSize()) {
        return;  // Still has enough keys
      }

      // Need to borrow or merge
      CoalesceOrRedistribute(ctx, guard);
      return;
    }

    // Internal page
    auto internal_page = guard.AsMut<InternalPage>();
    int child_index = internal_page->Lookup(key, comparator_);
    page_id_t child_page_id = internal_page->ValueAt(child_index);

    // Check if current internal page is safe (won't need merge/redistribute)
    // An internal page is safe if size > min_size (can afford to lose one key)
    bool is_safe = internal_page->GetSize() > internal_page->GetMinSize();

    if (is_safe) {
      // Release all ancestors
      while (!ctx.write_set_.empty()) {
        ctx.write_set_.pop_front();
      }
      // Release header page only if this node is safe
      ctx.header_page_ = std::nullopt;
    }

    ctx.write_set_.push_back(std::move(guard));
    current_page_id = child_page_id;
  }
}

INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::CoalesceOrRedistribute(Context &ctx, WritePageGuard &node_guard) {
  page_id_t node_page_id = node_guard.GetPageId();
  auto node = node_guard.AsMut<BPlusTreePage>();


  // Get parent
  WritePageGuard parent_guard = std::move(ctx.write_set_.back());
  ctx.write_set_.pop_back();
  auto parent = parent_guard.AsMut<InternalPage>();


  // Find the index of node in parent
  int node_index = -1;
  for (int i = 0; i < parent->GetSize(); ++i) {
    if (parent->ValueAt(i) == node_page_id) {
      node_index = i;
      break;
    }
  }


  // Safety check: node_index should always be found
  if (node_index == -1) {
    return;  // This should never happen
  }

  // If parent has only one child, it's underfull (except for root)
  if (parent->GetSize() == 1) {
    if (ctx.IsRootPage(parent_guard.GetPageId())) {
      // Parent is root with only one child
      if (node->IsLeafPage() && node->GetSize() == 0) {
      
        if (!ctx.header_page_.has_value()) {
          ctx.header_page_ = bpm_->WritePage(header_page_id_);
        }
        auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
        header_page->root_page_id_ = INVALID_PAGE_ID;
        ctx.root_page_id_ = INVALID_PAGE_ID;
        bpm_->DeletePage(node_page_id);
        bpm_->DeletePage(parent_guard.GetPageId());
      }
      return;
    }
    // Parent is not root but only has 1 child - this shouldn't happen in a valid B+tree
    // But we need to handle it: recursively process parent
    node_guard.Drop();
    CoalesceOrRedistribute(ctx, parent_guard);
    return;
  }

  // Determine sibling (prefer left sibling)
  int sibling_index = (node_index == 0) ? 1 : node_index - 1;
  page_id_t sibling_page_id = parent->ValueAt(sibling_index);
  WritePageGuard sibling_guard = bpm_->WritePage(sibling_page_id);


  // Key index between node and sibling in parent
  int key_index = (node_index == 0) ? 1 : node_index;

  if (node->IsLeafPage()) {
    auto leaf_node = node_guard.AsMut<LeafPage>();
    auto leaf_sibling = sibling_guard.AsMut<LeafPage>();


    // Check if we can redistribute
    if (leaf_sibling->GetSize() > leaf_sibling->GetMinSize()) {

      // Redistribute
      if (node_index == 0) {
        // Node is left of sibling, borrow first from sibling
        leaf_sibling->MoveFirstToEndOf(leaf_node);
        parent->SetKeyAt(key_index, leaf_sibling->KeyAt(0));
      } else {
        // Node is right of sibling, borrow last from sibling
        leaf_sibling->MoveLastToFrontOf(leaf_node);
        parent->SetKeyAt(key_index, leaf_node->KeyAt(0));
      }
      return;
    }


    // Merge: always merge into left node
    LeafPage *left_leaf;
    LeafPage *right_leaf;
    page_id_t right_page_id;
    if (node_index == 0) {
      left_leaf = leaf_node;
      right_leaf = leaf_sibling;
      right_page_id = sibling_page_id;
    } else {
      left_leaf = leaf_sibling;
      right_leaf = leaf_node;
      right_page_id = node_page_id;
    }



    right_leaf->MoveAllTo(left_leaf);
    left_leaf->SetNextPageId(right_leaf->GetNextPageId());



    // Remove entry from parent
    parent->RemoveAt(key_index);
  
    bpm_->DeletePage(right_page_id);
  } else {
    auto internal_node = node_guard.AsMut<InternalPage>();
    auto internal_sibling = sibling_guard.AsMut<InternalPage>();



    // Check if we can redistribute
    if (internal_sibling->GetSize() > internal_sibling->GetMinSize()) {
      // Redistribute
      if (node_index == 0) {
        // Node is left of sibling
        KeyType middle_key = parent->KeyAt(key_index);
        internal_sibling->MoveFirstToEndOf(internal_node, middle_key);
        parent->SetKeyAt(key_index, internal_sibling->KeyAt(0));
      } else {
        // Node is right of sibling
        // The sibling's last key becomes the new separator in parent
        // The old separator goes down to node
        KeyType middle_key = parent->KeyAt(key_index);
        KeyType new_separator = internal_sibling->KeyAt(internal_sibling->GetSize() - 1);
        internal_sibling->MoveLastToFrontOf(internal_node, middle_key);
        parent->SetKeyAt(key_index, new_separator);
      }
      return;
    }


    // Merge: always merge into left node
    InternalPage *left_internal;
    InternalPage *right_internal;
    page_id_t right_page_id;
    if (node_index == 0) {
      left_internal = internal_node;
      right_internal = internal_sibling;
      right_page_id = sibling_page_id;
    } else {
      left_internal = internal_sibling;
      right_internal = internal_node;
      right_page_id = node_page_id;
    }

    KeyType middle_key = parent->KeyAt(key_index);
    right_internal->MoveAllTo(left_internal, middle_key);

    // Remove entry from parent
    parent->RemoveAt(key_index);

    bpm_->DeletePage(right_page_id);
  }

  // Drop sibling guard
  sibling_guard.Drop();
  node_guard.Drop();



  // Check if parent is underfull
  if (ctx.IsRootPage(parent_guard.GetPageId())) {
    // Parent is root
    if (parent->GetSize() == 1) {
     
      // Root has only one child
      // Need to re-acquire header page if it was released
      if (!ctx.header_page_.has_value()) {
        ctx.header_page_ = bpm_->WritePage(header_page_id_);
      }
      auto header_page = ctx.header_page_->AsMut<BPlusTreeHeaderPage>();
      page_id_t new_root_id = parent->ValueAt(0);
      
      // Check if the new root would be an empty leaf - if so, tree should be empty
      WritePageGuard new_root_guard = bpm_->WritePage(new_root_id);
      auto new_root_page = new_root_guard.As<BPlusTreePage>();
      if (new_root_page->IsLeafPage() && new_root_page->GetSize() == 0) {
        header_page->root_page_id_ = INVALID_PAGE_ID;
        ctx.root_page_id_ = INVALID_PAGE_ID;
        bpm_->DeletePage(new_root_id);
        bpm_->DeletePage(parent_guard.GetPageId());
      } else {

        header_page->root_page_id_ = new_root_id;
        ctx.root_page_id_ = new_root_id;
        bpm_->DeletePage(parent_guard.GetPageId());
      }
    }
    return;
  }

  if (parent->GetSize() >= parent->GetMinSize()) {
    return;  // Parent still has enough entries
  }

  // Recursively handle parent
  CoalesceOrRedistribute(ctx, parent_guard);
}

/*****************************************************************************
 * INDEX ITERATOR
 *****************************************************************************/
/*
 * Input parameter is void, find the leftmost leaf page first, then construct
 * index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE {
  ReadPageGuard header_guard = bpm_->ReadPage(header_page_id_);
  auto header_page = header_guard.As<BPlusTreeHeaderPage>();
  page_id_t root_page_id = header_page->root_page_id_;

  if (root_page_id == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE();
  }

  // Find leftmost leaf using latch crabbing
  ReadPageGuard current_guard = bpm_->ReadPage(root_page_id);
  header_guard.Drop();

  while (true) {
    auto page = current_guard.As<BPlusTreePage>();

    if (page->IsLeafPage()) {
      return INDEXITERATOR_TYPE(bpm_, current_guard.GetPageId(), 0);
    }

    auto internal_page = current_guard.As<InternalPage>();
    page_id_t child_page_id = internal_page->ValueAt(0);
    ReadPageGuard child_guard = bpm_->ReadPage(child_page_id);
    current_guard = std::move(child_guard);
  }
}

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  ReadPageGuard header_guard = bpm_->ReadPage(header_page_id_);
  auto header_page = header_guard.As<BPlusTreeHeaderPage>();
  page_id_t root_page_id = header_page->root_page_id_;

  if (root_page_id == INVALID_PAGE_ID) {
    return INDEXITERATOR_TYPE();
  }

  // Find leaf containing key using latch crabbing
  ReadPageGuard current_guard = bpm_->ReadPage(root_page_id);
  header_guard.Drop();

  while (true) {
    auto page = current_guard.As<BPlusTreePage>();

    if (page->IsLeafPage()) {
      auto leaf_page = current_guard.As<LeafPage>();
      int index = leaf_page->KeyIndex(key, comparator_);
      return INDEXITERATOR_TYPE(bpm_, current_guard.GetPageId(), index);
    }

    auto internal_page = current_guard.As<InternalPage>();
    int child_index = internal_page->Lookup(key, comparator_);
    page_id_t child_page_id = internal_page->ValueAt(child_index);
    ReadPageGuard child_guard = bpm_->ReadPage(child_page_id);
    current_guard = std::move(child_guard);
  }
}

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t {
  ReadPageGuard header_guard = bpm_->ReadPage(header_page_id_);
  auto header_page = header_guard.As<BPlusTreeHeaderPage>();
  return header_page->root_page_id_;
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;

template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;

template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;

template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;

template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
