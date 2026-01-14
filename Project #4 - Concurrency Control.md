# Overview

In this project, you will add transaction support for BusTub by implementing optimistic multi-version concurrency control (MVOCC). The project consists of four required tasks, two optional bonus task, and two leaderboard benchmarks.

- [Task #1 - Timestamps](https://15445.courses.cs.cmu.edu/fall2024/project4/#task1)
- [Task #2.1 - Storage Format](https://15445.courses.cs.cmu.edu/fall2024/project4/#task2)
- [Task #2.2 - Sequential Scan / Tuple Retrieval](https://15445.courses.cs.cmu.edu/fall2024/project4/#task2.2)
- [Task #3 - MVCC Executors](https://15445.courses.cs.cmu.edu/fall2024/project4/#task3)
- [Task #4 - Primary Key Index](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4)

# Project Specification

Like previous projects, we have provided classes that define the APIs you must implement. Do not modify the signatures of the predefined functions or remove predefined member variables in these classes unless indicated. If you do, our test code will not work, and you will not receive credit for the project. You may add private helper functions and member variables to these classes as needed.

Here are the list of files you will likely need to modify in this project:

- [`src/include/concurrency/transaction_manager.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction_manager.h)
- [`src/concurrency/transaction_manager.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/concurrency/transaction_manager.cpp)
- [`src/include/execution/execution_common.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/execution_common.h)
- [`src/execution/execution_common.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/execution_common.cpp)
- [`src/include/execution/executors/seq_scan_executor.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/executors/seq_scan_executor.h)
- [`src/execution/seq_scan_executor.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/seq_scan_executor.cpp)
- [`src/include/execution/executors/index_scan_executor.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/executors/index_scan_executor.h)
- [`src/execution/index_scan_executor.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/index_scan_executor.cpp)
- [`src/include/execution/executors/insert_executor.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/executors/insert_executor.h)
- [`src/execution/insert_executor.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/insert_executor.cpp)
- [`src/include/execution/executors/update_executor.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/executors/update_executor.h)
- [`src/execution/update_executor.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/update_executor.cpp)
- [`src/include/execution/executors/delete_executor.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/execution/executors/delete_executor.h)
- [`src/execution/delete_executor.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/execution/delete_executor.cpp)
- [`src/include/concurrency/watermark.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/watermark.h)
- [`src/concurrency/watermark.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/concurrency/watermark.cpp)

And here is a list of functions / classes that might be helpful in this project:

- [`TableHeap`](https://github.com/cmu-db/bustub/blob/master/src/include/storage/table/table_heap.h): `MakeIterator`, `GetTuple`, `GetTupleMeta`, `UpdateTupleMeta`, `UpdateTupleInPlace`, `MakeIterator`, `MakeEagerIterator` (and for [Bonus Task 1](https://15445.courses.cs.cmu.edu/fall2024/project4/#bonus1) and beyond, everything with `Lock`).
- [`Tuple`](https://github.com/cmu-db/bustub/blob/master/src/include/storage/table/tuple.h): `SetRid`, `GetRid`, additional `Tuple` constructors, `Empty`, `IsTupleContentEqual`, `GetValue`.
- [`Value`](https://github.com/cmu-db/bustub/blob/master/src/include/type/value.h): `ValueFactory::Get____`, `ValueFactory::GetNullValueByType`, `CompareExactlyEquals`.
- [`Schema`](https://github.com/cmu-db/bustub/blob/master/src/include/catalog/schema.h): `GetColumn`, `GetColumnCount`.
- [`TransactionManager`](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction_manager.h): `UpdateUndoLink`, `GetUndoLink`, `GetUndoLog`, `GetUndoLogOptional`, `UpdateTupleAndUndoLink`, `GetTupleAndUndoLink`
- [`Transaction`](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction.h): All member functions are important, as well as the `UndoLink` and `UndoLog` structs.

You will likely need to frequently map an optional value to something else. You can use the following syntax to write more concise code (monadic operations): `auto x = opt.has_value() ? operation(*opt) : std::nullopt;`.

You can also use C++14 tuple unpacking syntax: `auto [meta, tuple] = iter->GetTuple();`.

The correctness of this project depends on the correctness of your implementation of Projects [#1](https://15445.courses.cs.cmu.edu/fall2024/project1) and [#2](https://15445.courses.cs.cmu.edu/fall2024/project2). You can get a full score in this project without a complete implementation of [Project #3](https://15445.courses.cs.cmu.edu/fall2024/project3), but this is simply because you will need to rewrite most of the access method executors you already implemented based on MVCC storage. Additionally, a working implementation of the optimizer rule that transforms a sequential scan into an index scan is required for [Task 4.2](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4.2). Finally, a working aggregation executor from [Project #3](https://15445.courses.cs.cmu.edu/fall2024/project3) is required to complete the leaderboard test in this project.

We do not provide solutions for previous projects.

## Task #1 - Timestamps

In BusTub, each transaction will be assigned two timestamps: a *read* timestamp and *commit* timestamp. We will walk through how those timestamps are assigned. In this task, you will need to implement this on the transaction manager so that it can assign timestamps correctly to transactions.

### Timestamp Allocation

When a transaction begins, it is assigned a read timestamp that is equal to the commit timestamp of the most recently committed transaction. At a high level, you can think of this as marking down / recording the timestamp of the latest atomic write into the database. The read timestamp determines what data can be safely and correctly read by a transaction. Or in other words, the read timestamp determines the latest version of a tuple that the current transaction can see.

When a transaction commits, it will be assigned a monotonically-increasing commit timestamp. The commit timestamp determines the serialization order of the transactions. Since these commit timestamps are unique, we can also uniquely identify committed transactions by their commit timestamp.

You will need to assign the transactions with the correct read timestamp and commit timestamp in this task. See `TransactionManager::Begin` and `TransactionManager::Commit` in [`src/include/concurrency/transaction_manager.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction_manager.h) for more information. We have already provided the starter code for `TransactionManager::Abort`, and you do not need to change anything in `Abort` in order to get full points for Task #1.

### Watermark

The **watermark** is the lowest read timestamp among all transactions that have not yet committed or aborted. If there's no such a transaction, the watermark is the latest commit timestamp. The easiest way of computing the watermark is to iterate over all transactions in the transaction manager map and find the minimum `read_ts` among all in-progress transactions.

However, this simple strategy is very inefficient. In this task, you will need to implement an algorithm in `O(log N)` time complexity that computes the watermark. Please refer to `watermark.h` and `watermark.cpp` for more information. You will also need to call `Watermark::AddTxn` and `Watermark::RemoveTxn` when a transaction starts / commits / aborts.

There are many ways to do this. The reference solution implements an amortized `O(1)` algorithm using a hash map, and there is additionally a useful [container](https://en.cppreference.com/w/cpp/container) in the C++ standard library that might make an `O(log N)` implementation *very* easy.

You should pass all test cases in the [`TxnTimestampTest`](https://github.com/cmu-db/bustub/blob/master/test/txn/txn_timestamp_test.cpp) suite at this point.

## Task #2 - Storage Format and Sequential Scan

BusTub stores transaction data in three places: the table heap, the transaction manager, and inside each transaction's workspace. The table heap always contains the latest tuple data. The transaction manager stores a pointer to the latest undo log for every tuple (`PageVersionInfo`). Transactions store the undo logs that they create, which record how a transaction has modified a tuple.

To retrieve a tuple at any given read timestamp, you will need to (1) fetch all modifications (aka. undo logs) that happened after the given timestamp, and (2) roll back those modifications (“undo” the undo logs) from the latest version of the tuple to recover the past version of that tuple.

This is similar to the delta table storage model that we covered in the lectures, except that there is no physical “delta table” to store the delta records. Instead, these records are stored within the workspace of each transaction (not being persisted on the disk) so as to simplify the implementation.

### Data Structures & Helper Functions

This section is an introduction to guide you through the data structures you will need for tuple reconstruction and further operations. We would recommend reading this introduction together with the starter code. You come back to this section if you encounter any problems or confusion in other tasks.

The DBMS stores `Tuple` and `TupleMeta` data in `TableHeap` ([`src/include/storage/table_heap.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/storage/table_heap.h)). You can call helper functions like `GetTuple` or `GetTupleMeta` to get that data, `UpdateTupleInPlace` to update tuple for single-threaded test cases, and `InsertTuple` to insert tuples into the table heap (these functions are defined in `table_heap.h`). You may notice that there are also functions like `UpdateTupleInPlaceWithLockAcquired`, which are functions you will use for the concurrent tasks.

The transaction header ([`src/include/concurrency/transaction.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction.h)) contains the classes and objects used to track a transaction's runtime behavior and state.

The `UndoLog` struct stores the information about the modification / deletion of a tuple by a transaction. Task 2.1 introduces the format of `UndoLog` in detail. One can reconstruct tuples based on these `UndoLog`s. Each transaction stores a vector of `UndoLog`s deltas of every tuple that the transaction has modified. For example, if txn1 updates tuple 1 and tuple 2, txn1 will store an UndoLog for both tuple 1 and tuple 2. The transaction will record both the delta between the previous versions of tuple 1 and tuple 2 as well as txn1's version of them. One can call `ModifyUndoLog` to modify an existing `UndoLog` and `AppendUndoLog` to append new `UndoLog`s ([`src/include/concurrency/transaction.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction.h)). By storing all of the `UndoLog` of a single transaction together, we can easily make updates to these modified tuples and their version info when the transaction commits or aborts.

The `UndoLink` struct is the pointer to the `UndoLog`. We use `UndoLink` to link all the `UndoLog` for each tuple together. They are defined as below:

```
/** Represents a link to a previous version of this tuple */
struct UndoLink {
  /* Previous version can be found in which txn */
  txn_id_t prev_txn_{INVALID_TXN_ID};
  /* The log index of the previous version in `prev_txn_` */
  int prev_log_idx_{0};
};
```

An `UndoLink { prev_txn_: txn5, prev_log_idx_: i }` points to the `i`th `UndoLog` in txn5's `undo_logs_`s buffer. You can get the target `UndoLog` from given `UndoLink` by calling `GetUndoLog` and `GetUndoLogOptional` ([`src/concurrency/transaction_manager_impl.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/concurrency/transaction_manager_impl.cpp)). If the `prev_txn_` in the `UndoLink` has an invalid transaction id, it means that the `UndoLink` is invalid and it doesn't point to any valid `UndoLog`, so you only want to use `GetUndoLog` when you know the `UndoLink` is valid, otherwise you can use `GetUndoLogOptional`.

### Tuple Reconstruction

In this task, you will implement the tuple reconstruction algorithm via the `ReconstructTuple` function, defined in `execution_common.cpp`. Note that during this project, you will likely find that many functionalities can be shared by different components in the system. You can define helper functions in `execution_common.cpp`.

`ReconstructTuple` takes 4 things: A tuple schema, a base tuple plus its metadata (both stored in the table heap), and a list of undo logs in order of most recent modification to oldest modification. 

Base tuples (under "latest version in table heap") always store a value for every column in their schema (or in other words, they are complete and valid tuples). Undo logs, however, only contain the columns that were changed by an operation. Undo logs also have an `is_delete` flag that represents the deletion of the entire tuple.

Note that both the base tuple metadata and the undo logs will have `is_delete` flags, and they will not always be equal. In task 4.2, you will have to "insert" a tuple into an existing RID, and therefore you will need this `is_delete` flag in your `UndoLog` to perform this kind of operation (imagine inserting and deleting the same exact tuple in a cycle). An example of the `is_delete` flag works is illustrated below. **Make sure you understand that these undo logs are going backwards in time.** 

`ReconstructTuple` should apply all modifications provided to the function *without* looking at the timestamp in the metadata or undo logs. It does not need to access data other than the ones provided in the function parameter list. In other words, make sure you are not passing too many undo logs to `ReconstructTuple`.

`UndoLog` represents a partial modification to some tuple (at some point in time determined by the `ts_` field). The `modified_fields_` member in `UndoLog` is a vector of `bool` that has the same length as the number of columns in the table schema. If one of the booleans is set to `true`, it indicates that the corresponding field in the tuple has been updated by that `UndoLog`. For example, if the 3rd element (index 2) of the `modified_fields_` vector is set to `true`, then that means the third column of the tuple was updated.

The `tuple_` field contains the partial `Tuple`, and it should have the same number of values / columns as the `modified_fields_` vector has `true`s. To retrieve a value from the partial tuple, you will need to construct a partial `Schema` based on the table schema and the modified fields. You can then use that partial `Schema` to extract values out of the partial `Tuple`.

The timestamp (`ts_`) is the *commit* timestamp that this `UndoLog` corresponds to. We also store a link to the next `UndoLog` (`prev_version_` is stored via an `UndoLink`). If an `UndoLog` is the last in the version chain, TxnId (which corresponds to `prev_txn_` inside `UndoLink` in the code) will be set to `INVALID_TXN`. You can use the `prev_version_.IsValid()` helper to check this quickly. As a reminder, you do **not** need to use or even examine the timestamp (`ts_`) field and the previous version (`prev_version_`) field in `ReconstructTuple`, as `prev_version_` should only be used by the caller of `ReconstructTuple` to figure out what `UndoLog`s to place in the input vector.

In the example above, we are storing tuples with 4 columns. This specific `UndoLog` represents a modification of fields 2 and 3. Try to write out pseudocode (on paper) of how to reconstruct the past tuple with these 2 specific fields changed back. Then, try to generalize that algorithm for any type of input tuple, any number of fields modified, and for any number of undo logs. Once you've done that, you can write `ReconstructTuple`!

### Sequential Scan (Tuple Retrieval)

In this task, you will need to rewrite your sequential scan executor from [Project #3](https://15445.courses.cs.cmu.edu/fall2024/project3) to support retrieving data from the past (based on the read timestamp of a transaction).

For every tuple that your new sequential scan executor scans from the table heap, it should retrieve all of the undo logs for that tuple up to the transaction read timestamp, reconstruct the past tuple version, and then output that past tuple. You will need to implement the `CollectUndoLogs` helper function in `execution_common.cpp`. This function returns all of the undo logs you need to reconstruct the tuple with respect to the given transaction's read timestamp.

Given the current transaction's read timestamp, there are 3 cases you will need to handle:

1. The tuple in the table heap is the most recent data relative to the read timestamp. You can figure this out by checking the timestamp in the tuple's metadata. In this case, no undo needs to be performed, and `CollectUndoLogs` should return an empty vector.
2. The tuple in the table heap has either been modified by another uncommitted transaction, or it is newer than the transaction read timestamp. In this case, you will need to iterate the version chain to collect all undo logs that are after the read timestamp.
3. The tuple in the table heap contains modifications by the current transaction. In other words, we are reading a tuple that we ourselves have modified. An explanation of this case is below.

In order to support case 3 without making changes to the structure of our timestamps (which are just `int64_t`), we will use the higher bits of the timestamps as tags to represent "temporary" timestamps. In BusTub, a commit timestamp is valid if it is in between 0 and `TXN_START_ID - 1`. `TXN_START_ID` is defined as the *second* most significant bit of a 64-bit integer (`1 << 62`).

If the second most significant bit of a timestamp is set to 1 (`& 1 << 62`), it means that the tuple has been modified by a transaction and that transaction has not been committed yet. We call this timestamp a “temporary transaction timestamp”, which is computed via `TXN_START_ID + txn_human_readable_id = temp_txn_id`. We adopt this methodology to distinguish between a committed tuple with a commit timestamp and an uncommitted tuple under some specific transaction ID. Note that `UndoLog`s should never contain temporary transaction timestamps (we will explain in later sections).

*The reason we do not use the actual most significant bit (`1 << 63`) is so that we can continue to compare temporary timestamps in a straightforward way with `<` and `>`. Setting the most significant bit would cause timestamps to be negative.*

The first transaction ID in BusTub is `TXN_START_ID`, and IDs are monotonically increasing. **Make sure you understand that transaction IDs are \*not\* the same as commit timestamps, even though both are monotonically increasing.** Since `TXN_START_ID` is a very large number that is hard to interpret, we will generate a human-readable id by stripping the highest bit when logging and debugging. You should not need to manually calculate the temporary timestamp for uncommitted transactions, and you can use the existing helper function `GetTransactionTempTs` to return temporary timestamp for this transaction ([`src/include/concurrency/transaction.h` ](https://github.com/cmu-db/bustub/blob/master/src/include/concurrency/transaction.h)).

We will use the notation `txn***`, where `***` is a human-readable ID, for representing transaction IDs. For example, `txn42` represents the transaction with ID `TXN_START_ID + 42`, or the transaction with a human-readable ID of 42. Suppose that the current transaction has a human-readable ID of 3, and it scans a base tuple with timestamp `TXN_START_ID + 3`. The transaction then knows that it itself was the most recent modifier of the tuple. Handling this sub-case of case 3 is equivalent to handling case 1. Think about what should happen if it sees the temporary transaction timestamp of a *different* uncommitted transaction.

#### Examples

Here's another example: let's say that `txn9` updates tuple A, which means tuple A's timestamp will be set to `TXN_START_ID + 9`. When `txn9` eventually commits, tuple A's timestamp will be replaced with `txn9`'s *commit* timestamp. In code, this will look like the following:

- `txn9` modifies tuple A.
- `txn9` uses `GetTransactionTempTs` to set tuple A's timestamp to `TXN_START_ID + 9`.
- When `txn9` commits, it replaces tuple A's timestamp with its new commit timestamp via `GetCommitTs`.
- Other transactions can use tuple A's timestamp to distinguish between whether it has been modified by a committed or uncommitted transaction.
- You can do this by simply comparing the timestamp with `TXN_START_ID`.

## Task #3 - MVCC Executors

In this section, you will need to implement the data modification executors. This includes the insert executor, delete executor, and update executor. Starting from this task, your implementation will not be compatible with Project #3, as we only support schemas of fixed-sized data types.

### Insert Executor

Your insert executor implementation should be very similar to the one in [Project #3](https://15445.courses.cs.cmu.edu/fall2024/project3). You can create a new tuple in the table heap, and you will need to correctly construct the tuple's metadata. The timestamp in the table heap should be set to the transaction temporary timestamp, as described in [Task 2.2](https://15445.courses.cs.cmu.edu/fall2024/project4/#task2.2). You should also add the RID to the write set via `AppendWriteSet` at this point. 

We have provided the helper functions `UpdateTupleInPlace` and `UpdateUndoLink` to update the tuple in the table heap and the undo link respectively. These functions mimic an atomic compare-and-swap operation, where you will need to provide a `check` function. The pseudo code for the two functions are as below:

```
UpdateUndoLink(rid, new_undo_link, check_function) {
  take the table heap lock / undo link lock
  retrieve the data from table heap / undo link
  call user-provided check function, if check failed, return false
  update the data and return true
}
```

#### Aside

All test cases for this task are single-threaded, and therefore you can simply pass a `nullptr` to the `check` parameter to skip the check and use `UpdateTupleInPlace` and `UpdateUndoLink` separately. Keep in mind that for the future concurrent test cases, you will need to get / update both the `Tuple` *and* the `UndoLink` atomically so that other transactions cannot change another transaction's intermediate result. Consider the following scenario:

1. `txn1` calls `GetTuple` to check whether it can update a tuple.
2. `txn2` modifies the tuple and its `UndoLink`.
3. `txn1` then calls `GetUndoLink` and gets the incorrect `UndoLink`.
4. `txn1` updates the tuple and `UndoLink` based on incorrect information.

In this example, you might want to use `UpdateTupleAndUndoLink` and `GetTupleAndUndoLink` to get/set atomically ([`src/concurrency/transaction_manager_impl.cpp` ](https://github.com/cmu-db/bustub/blob/master/src/concurrency/transaction_manager_impl.cpp)). Starting at [Task 4.2](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4.2), you may need to implement the `check` logic to detect write-write conflicts when there are multiple threads updating a tuple and its metadata / `UndoLink` concurrently.

### Commit

Only one transaction is allowed to execute the `Commit` function at a time, and you should ensure this by using the `commit_mutex_` in the transaction manager. In this task, you will need to extend your `Commit` implementation in the transaction manager with transaction commit logic. Here is some rough pseudocode:

1. Take the commit mutex.
2. Obtain a commit timestamp (you will likely need to do a `.load() + 1` instead of `.fetch_add(1)` here, think about why in relation to `Begin`).
3. Iterate through every tuple that has been modified by this transaction (via the write set) and set the timestamp of the base tuples to the commit timestamp. Note that you will need to maintain the write set in all modification executors (insert, update, delete).
4. Set the transaction to the `COMMITTED` state.
5. Update the commit timestamp of the transaction.
6. Update `last_committed_ts_` (you can do the `.fetch_add(1)` here).

### Generate Undo Log

Before implementing the update and delete executors, you will need to implement `GenerateNewUndoLog` and `GenerateUpdatedUndoLog`. Given the original base tuple and the modified target tuple, you should return the `UndoLog` that should be stored in the transaction making the modification.

Make sure you understand the difference between `GenerateNewUndoLog` and `GenerateUpdatedUndoLog`. Suppose a transaction updates a tuple several times. We expect only one `UndoLog` for every update within a specific transaction. `GenerateNewUndoLog` is used for every first modification of each tuple. After that, `GenerateUpdatedUndoLog` is used to consolidate modifications into one `UndoLog`.

There are three cases to consider:

1. Update: In this case, generate the `UndoLog` based on base tuple and target tuple. If this is not the first update within this transaction, combine it with the original `UndoLog` via `GenerateUpdatedUndoLog`. **Note that a transaction should hold at most \*one\* undo log for each RID. If a transaction needs to update a tuple twice, it should only update the base tuple and its current undo log.**
2. Delete: In this case, you need to store the entire tuple in the `UndoLog` so that the entire tuple can be reconstructed. Think about how you would achieve this with several modifications within a transaction.
3. Insert: The insertion you implemented in Task 3.1 always creates a new tuple in the table heap with a new RID. In other words, you never need a `UndoLog` for an insertion. However, in Task 4.2, you might have to insert a tuple back into a deleted tuple. You will know it's an insert case when the `base_tuple` is a `nullptr`.

You will find `Tuple::IsTupleContentEqual` and `Value::CompareExactlyEquals` useful when computing the `UndoLog`.

### Update & Delete Executor

In this task, you will need to implement the logic that actually generates `UndoLog`s and updates the table heap base tuples. The update and delete executors are quite similar.

Before updating or deleting a tuple, you will need to check for write-write conflicts. There are a few cases to be aware of. If a tuple is being modified by an uncommitted transaction, no other transactions are allowed to modify it. If they do, there will be a write-write conflict and the transaction conflicting with a previous transaction should be *aborted*. Another write-write conflict case is when a transaction A deletes a tuple and commits, and another transaction B that starts before A deletes the same tuple after transaction A has committed. The transaction state should be set to TAINTED when a write-write conflict is detected, and you will need to throw an `ExecutionException` in order to mark the SQL statement as failed. `ExecuteSqlTxn` will return `false` if there is an execution exception. At this point, we do not require you to implement the actual abort logic. The test cases in this task will not call the `Abort` function.

Your update executor should be implemented as a pipeline breaker: it should first store all tuples from the child executor to a local buffer before writing any updates. After that, it should pull the tuples from the local buffer, compute the updated tuple, and then perform the updates on the table heap.

At this point, all test cases are single-threaded, and therefore you do not need to think hard about race conditions that might occur during the update / delete process. The only condition for detecting write-write conflict is to check the timestamp of the base tuple metadata.

Let's go through the example above, where we show the 3 different cases you will need to handle before making any changes.

- In case (1), `txn10` has deleted the (A, 2) tuple and has not committed yet. Suppose `txn9` has a read timestamp of 3. `txn9` can then still read the old version of the tuple (A, 2).
- In case (2), if any other transactions other than `txn9` try to update / delete this B tuple, they will need to abort. For example, if `txn10` eventually needs to update / delete the tuple, `txn10` should be aborted with a write-write conflict.
- In case (3), there was some other transaction that updated (C, 2) to (C, 4) with a commit timestamp of 4. `txn9` can read an old version of the tuple (C, 2). Again, if `txn9` eventually needs to update / delete the tuple, `txn9` should be aborted with a write-write conflict, because there is a *newer* update that happens after the transaction read timestamp.
- There is also a 4th case, where a transaction wants to update a modification it made itself (self modification). If a tuple has already been modified by the current transaction, you should not regard this as write-write conflict.

After checking the write-write conflict (you should write a helper function for that), you can proceed with implementing the update / delete logic:

- Create the undo log for the modification by `GenerateNewUndoLog` or `GenerateUpdatedUndoLog`.
- Update the next undo link of the tuple to point to the new undo log.
- Update the base tuple and metadata in the table heap (this step can be done with the previous step atomically using `UpdateTupleAndUndoLink`).

**Make sure you understand these diagrams before you start implementing your executors. If you have any questions, please ask us for clarifications!**

In this project, we will always use fixed-sized types, and therefore `UpdateTupleInPlace` should always succeed without throwing an exception.

Putting everything together for update / deletes, you should:

- Get the RID from the child executor.
- Generate the updated tuple.
- For self-modification, update the table heap tuple, and optionally the undo log in the current transaction if there is one.
- Otherwise, generate the undo log, and link them together.

At this point, you should pass everything in the `TxnExecutorTest` test besides the garbage collection test case.

### Stop-the-world Garbage Collection

In the code we have given you, once we have added the transaction into the transaction map, we never remove it. We do this because transactions with a lower read timestamp might need to read the undo logs stored in the previous committed or aborted transactions. However, imagine if we have had thousands or even millions of transactions. It is likely that many of the past transactions have been completely overwritten by more recent ones, and we no longer need to store their undo logs. In this task, you will need to implement a simple garbage collection strategy that removes unused transactions.

Garbage collection is triggered manually when `GarbageCollection` is called. The test cases will only call this function when all transactions are paused. Therefore, you do not need to worry too much about race conditions when doing garbage collection. In [Task 1](https://15445.courses.cs.cmu.edu/fall2024/project4/#task1), you have already implemented an algorithm to compute the watermark (the lowest read timestamp in the system). In this task, you will need to remove all transactions that do not contain any undo logs visible to a transaction with the lowest read timestamp.

You will need to traverse the table heap and the version chain to identify undo logs that are still accessible by a transaction with the lowest read timestamp (make sure that you understand this: an undo log that is invisible to this transaction should be invisible to *all* transactions). If a transaction is committed / aborted, and does not contain any undo logs visible to a transaction with the lowest read timestamp, you can simply remove it from the transaction map.

The example below illustrates the case where the watermark timestamp is 3 and we have `txn1`, `txn2`, and `txn9` committed. `txn1`'s undo logs are no longer accessible because every undo log with commit timestamp 1 has been overwritten by updates with commit timestamps less than or equal to 3. Thus we can directly remove `txn1`. `txn2`'s undo log for tuple (A, 2) is not accessible, but its undo log for tuple (C, 2) *is* still accessible because there has been no additional updates, so we cannot remove it right now.

After removing `txn1`, there will be dangling pointers to a removed undo log, as indicated in dashed lines. You DO NOT need to update the previous undo log to modify the dangling pointer and make it an invalid pointer, and it is fine to leave it there for this project. **If everything in your implementation is correct, your sequential scan executor should never even attempt to dereference these dangling pointers, as they are below the watermark.** However, we still recommend you to add some asserts in your code to ensure this will never happen.

At this point, you should pass the `TxnExecutorTest`.

## Task #4 - Primary Key Index

BusTub supports primary key indexes, which can be created in the following way:

```
CREATE TABLE t1(v1 int PRIMARY KEY);
CREATE TABLE t1(v1 int, v2 int, PRIMARY KEY(v1, v2));
```

When the primary key is specified in a `CREATE TABLE` statement, BusTub will automatically create an index with its `is_primary_key` property set to `true`. In BusTub, a table can have at most one primary key index. Primary key indexes ensure the uniqueness of the primary key. In this task, you will need to handle primary key indexes in your MVCC executors. The test cases will not create secondary indexes using `CREATE INDEX`, and thus you do not need to maintain secondary indexes in this task.

### Index Insert

You will need to modify your insert executor to correctly handle the primary key index. At the same time, you will also need to think about the case where multiple transactions are inserting the same primary key from multiple threads. Inserting into an index can be done with the following steps:

1. First, check if the tuple already exists in the index. If it exists, abort* the transaction.
   - This only applies to [Task 4.1](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4.1). If you are going to implement [Task 4.2](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4.2), then it is possible that the index points to a deleted tuple, and in this case, you should *not* abort.
   - You only need to set the transaction state to `TAINTED` in [Task 4](https://15445.courses.cs.cmu.edu/fall2024/project4/#task4). `TAINTED` means that the transaction is about to be aborted, but the data has not been cleaned up yet. You do not need to implement the actual abort process, which is a bonus task. The tainted transaction will leave some tuple in the table heap, and you do not need to clean it up. When another transaction inserts into the same place and detects a write-write conflict, it should still be regarded as a conflict. After setting the transaction to `TAINTED` state, you will also need to throw an `ExecutionException` so that `ExecuteSql` will return `false` and the test case will know that the transaction / SQL was aborted.
2. Next, create a tuple on the table heap with a temporary transaction timestamp.
3. After that, insert the tuple into the index. Your index should return `false` if the unique key constraint is violated.

Between steps (1) and (3), it is possible that other transactions are doing the same thing. A new entry could be created in the index before the current transaction could create it. In this case, you will need to abort the transaction, and there will be a tuple in the table heap that is not referenced by any entry in the index.

In this example, let us go through `txn9` attempting to insert A, B, and C separately (assuming the only column of the tuple is the primary key). Assume that A already exists in the index, and C has been inserted by an uncommitted transaction. We have removed the `PageVersionInfo` structure in the diagram for clarity.

- Inserting A: the key already exists in the index, violating the uniqueness requirement for primary key, thus aborting the transaction.
- Inserting B: as there is no conflict in the index, first create a tuple in the table heap, and then insert the RID of the newly-created tuple into the index.
- Inserting C: we assume here that there is another `txn10` also trying to insert C. `txn9` first detects no conflict in the index and creates a tuple in the table heap. Then, in the background, `txn10` does (2) and (3), creating a tuple and updating the index. When `txn9` tries inserting into the index in step (4), there will be a unique key violation reported by the index, and therefore `txn9` should go into the `TAINTED` state.

 **You do** not **need to implement the MVCC index scan executor at this point. Our test case will use range queries instead of equal queries to avoid the sequential scan to index scan rule being invoked, so that sequential scans will not be converted to index scans.**

Once you finish this, you should pass the first concurrent test case in this project, where we test if your implementation works correctly when multiple threads insert the same key.

### Index Scan, Delete, & Update

In this task, you will need to add index support for the delete and update executors, as well as the MVCC index scan executor.

Once an entry is created in the index, it will always point to the same RID and will NOT be removed even if a tuple is marked deleted. We do this so that an earlier transaction can still access the history with the index scan executor. To support this, you will need to revisit your insert executor. Consider the case that the insert executor inserts into a tuple which has been removed by the delete executor. Your implementation should update the deleted tuple instead of creating a new entry, because an index entry always points to the same RID once created. You will need to correctly handle the write-write conflict detection and unique constraint detection.

In this example, tuple (B, 2) has been deleted by a transaction with commit timestamp 3. We DO NOT remove the entry from the index when a tuple is deleted, and therefore the index may point to a deletion marker, and will ALWAYS point to the same RID once it is there. When `txn9` inserts (B, 3) into the table with the insert executor, it should NOT create a new tuple. Instead, it should update the deletion marker to the inserted tuple, as if it were an update.

You will also need to think about other race conditions at this point. For example, if multiple transactions are updating the `UndoLink` at the same time. You should correctly abort some of them and let *exactly* one of them proceed without losing any data. Starting from this task, you will need to use the atomic helper function `UpdateTupleAndUndoLink/GetTupleAndUndoLink` and pass in the `check` function to avoid race conditions.

You should observe in the above example, there will be a small amount of time when the table heap contains a (deleted) tuple with the same timestamp as the first undo log. Your sequential scan executor should also handle this case correctly after you have implemented updates and deletes.

### Primary Key Updates

You will need to handle when the primary key gets updated. In this case, the update should be implemented as a delete on the original key and an insert on the new key.