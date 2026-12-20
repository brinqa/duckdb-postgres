//===----------------------------------------------------------------------===//
//                         DuckDB
//
// yugabyte_range_splits.hpp
//
//
//===----------------------------------------------------------------------===//

#pragma once

#include "duckdb/common/common.hpp"
#include "duckdb/common/vector.hpp"

namespace duckdb {

//! A column of the primary key of a range-sharded YugabyteDB table
struct YugabytePrimaryKeyColumn {
	//! The name of the column
	string name;
	//! The name of the type of the column (pg_type.typname)
	string type_name;
	//! Whether the column is sorted in descending order
	bool descending = false;
};

class YugabyteRangeSplits {
public:
	//! Builds the filter of every scan task of a range-sharded table from the split clause of the table, as returned
	//! by yb_get_range_split_clause. A table with N split points has N + 1 tasks, every task reads the primary keys
	//! between two split points. The result is empty, and the table is read by a single task, unless every key column
	//! is ascending and of a type whose order is the same in YugabyteDB and in a SQL comparison, and the split points
	//! increase strictly.
	static vector<string> BuildTaskFilters(const vector<YugabytePrimaryKeyColumn> &primary_key,
	                                       const string &split_clause);
};

} // namespace duckdb
