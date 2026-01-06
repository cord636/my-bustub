//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// lru_k_replacer.cpp
//
// Identification: src/buffer/lru_k_replacer.cpp
//
// Copyright (c) 2015-2022, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "buffer/lru_k_replacer.h"
#include "common/exception.h"

namespace bustub {

LRUKReplacer::LRUKReplacer(size_t num_frames, size_t k) : replacer_size_(num_frames), k_(k) {}

auto LRUKReplacer::Evict() -> std::optional<frame_id_t> {
  std::lock_guard<std::mutex> lock(latch_);
  frame_id_t victim_fid = -1;
  size_t max_dist = 0;
  bool found_inf = false;
  bool found = false;
  // If multiple frames have +inf backward k-distance, the replacer evicts the frame with the earliest overall timestamp
  size_t inf_earliest_timestamp = std::numeric_limits<size_t>::max();

  for (auto &pair : node_store_) {
    auto &node = pair.second;
    if (!node.IsEvictable()) {
      continue;
    }
    size_t dist = node.GetKDistance(current_timestamp_);
    size_t earliest_ts = node.GetEarliestTimestamp();

    if (dist == std::numeric_limits<size_t>::max()) {
      // Handle +inf distance
      // We want the frame with the earliest overall timestamp
      if (!found_inf) {
        // First +inf found, replaces any finite distance
        victim_fid = node.GetFid();
        inf_earliest_timestamp = earliest_ts;
        found_inf = true;
        found = true;
      } else {
        // Already found a +inf frame, compare timestamps (LRU)
        if (earliest_ts < inf_earliest_timestamp) {
          victim_fid = node.GetFid();
          inf_earliest_timestamp = earliest_ts;
        }
      }
    } else {
      // Handle finite distance
      // Only consider if we haven't found a +inf distance yet
      if (!found_inf) {
        if (dist > max_dist) {
          max_dist = dist;
          victim_fid = node.GetFid();
          found = true;
        } else if (dist == max_dist) {
           // If distances are equal, strictly speaking the problem doesn't specify tie-breaking for finite distances. 
           // Usually LRU is a good tie breaker (earliest timestamp). 
           // "evict frame with earliest overall timestamp" applies to "+inf" case. 
           // But actually "LRU-K" usually implies LRU among max K-distance.
           // Let's check earliest_ts.
           if (found && earliest_ts < node_store_[victim_fid].GetEarliestTimestamp()) {
               victim_fid = node.GetFid();
           }
        }
      }
    }
  }

  if (found) {
    node_store_.erase(victim_fid);
    curr_size_--;
    return victim_fid;
  }
  return std::nullopt;
}

void LRUKReplacer::RecordAccess(frame_id_t frame_id, [[maybe_unused]] AccessType access_type) {
  std::lock_guard<std::mutex> lock(latch_);
  if (static_cast<size_t>(frame_id) > replacer_size_) {
    throw Exception("Invalid frame_id");
  }
  current_timestamp_++;
  if (node_store_.find(frame_id) == node_store_.end()) {
    node_store_.emplace(frame_id, LRUKNode(frame_id, k_));
  }
  node_store_[frame_id].AddHistory(current_timestamp_);
}

void LRUKReplacer::SetEvictable(frame_id_t frame_id, bool set_evictable) {
  std::lock_guard<std::mutex> lock(latch_);
  if (static_cast<size_t>(frame_id) > replacer_size_) {
    throw Exception("Invalid frame_id");
  }
  if (node_store_.find(frame_id) == node_store_.end()) {
    return;
  }

  LRUKNode &node = node_store_[frame_id];
  if (node.IsEvictable() && !set_evictable) {
    curr_size_--;
  } else if (!node.IsEvictable() && set_evictable) {
    curr_size_++;
  }
  node.SetEvictable(set_evictable);
}

void LRUKReplacer::Remove(frame_id_t frame_id) {
  std::lock_guard<std::mutex> lock(latch_);
  if (node_store_.find(frame_id) == node_store_.end()) {
    return;
  }
  LRUKNode &node = node_store_[frame_id];
  if (!node.IsEvictable()) {
    throw Exception("Called Remove on non-evictable frame");
  }
  node_store_.erase(frame_id);
  curr_size_--;
}

auto LRUKReplacer::Size() -> size_t {
  std::lock_guard<std::mutex> lock(latch_);
  return curr_size_;
}

}  // namespace bustub
