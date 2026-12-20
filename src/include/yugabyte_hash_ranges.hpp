//===----------------------------------------------------------------------===//
//                         DuckDB
//
// yugabyte_hash_ranges.hpp
//
//
//===----------------------------------------------------------------------===//

#pragma once

#include "duckdb/common/common.hpp"
#include "duckdb/common/vector.hpp"

namespace duckdb {

//! The hash codes read by one scan task of a hash-sharded YugabyteDB table, both ends are inclusive
struct YugabyteHashRange {
	uint32_t first_hash_code = 0;
	uint32_t last_hash_code = 0;
};

class YugabyteHashRanges {
public:
	//! YugabyteDB hashes the partition key of a table into 16 bits
	static constexpr uint32_t HASH_CODE_COUNT = 65536;

	//! Splits the hash codes into the given number of equal ranges, the last range takes the remainder
	static vector<YugabyteHashRange> Equal(idx_t count);

	//! Builds one range per tablet from the partition bounds that YugabyteDB reports for it. Every bound is the hex
	//! encoding of the partition key bytes: two bytes for a hash code, empty for the start of the first tablet and
	//! the end of the last one. The result is empty unless the tablets cover all hash codes without a gap or overlap.
	static vector<YugabyteHashRange> FromTabletBounds(const vector<std::pair<string, string>> &tablet_bounds,
	                                                  idx_t num_tablets);

	//! Cuts every range into the given number of equal parts, a range with fewer hash codes is cut into fewer parts
	static vector<YugabyteHashRange> Split(const vector<YugabyteHashRange> &ranges, idx_t parts);
};

} // namespace duckdb
