#include "concurrency/watermark.h"
#include <exception>
#include "common/exception.h"

namespace bustub {

auto Watermark::AddTxn(timestamp_t read_ts) -> void {
  if (read_ts < commit_ts_) {
    throw Exception("read ts < commit ts");
  }

  // Increment the count for this read_ts
  current_reads_[read_ts]++;
  ordered_reads_[read_ts]++;

  // Update watermark - the minimum is always at the beginning of the ordered map
  watermark_ = ordered_reads_.begin()->first;
}

auto Watermark::RemoveTxn(timestamp_t read_ts) -> void {
  // Decrement the count for this read_ts in both maps
  auto it = current_reads_.find(read_ts);
  if (it != current_reads_.end()) {
    it->second--;
    if (it->second == 0) {
      current_reads_.erase(it);
    }
  }

  auto it2 = ordered_reads_.find(read_ts);
  if (it2 != ordered_reads_.end()) {
    it2->second--;
    if (it2->second == 0) {
      ordered_reads_.erase(it2);
    }
  }

  // Update watermark
  if (ordered_reads_.empty()) {
    watermark_ = commit_ts_;
  } else {
    watermark_ = ordered_reads_.begin()->first;
  }
}

}  // namespace bustub
