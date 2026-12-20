#include "yugabyte_hash_ranges.hpp"

#include <algorithm>

namespace duckdb {

vector<YugabyteHashRange> YugabyteHashRanges::Equal(idx_t count) {
	count = MaxValue<idx_t>(1, MinValue<idx_t>(count, HASH_CODE_COUNT));
	uint32_t range_size = HASH_CODE_COUNT / static_cast<uint32_t>(count);
	vector<YugabyteHashRange> result;
	for (idx_t i = 0; i < count; i++) {
		YugabyteHashRange range;
		range.first_hash_code = static_cast<uint32_t>(i) * range_size;
		range.last_hash_code = (i == count - 1) ? HASH_CODE_COUNT - 1 : range.first_hash_code + range_size - 1;
		result.push_back(range);
	}
	return result;
}

//! Parses the hex encoding of a partition key bound. An empty bound has the given default value. Returns false if the
//! bound is not a two byte hash code.
static bool ParseHashBound(const string &hex, uint32_t default_value, uint32_t &result) {
	if (hex.empty()) {
		result = default_value;
		return true;
	}
	if (hex.size() != 4) {
		return false;
	}
	uint32_t value = 0;
	for (auto c : hex) {
		uint32_t digit;
		if (c >= '0' && c <= '9') {
			digit = static_cast<uint32_t>(c - '0');
		} else if (c >= 'a' && c <= 'f') {
			digit = static_cast<uint32_t>(c - 'a') + 10;
		} else if (c >= 'A' && c <= 'F') {
			digit = static_cast<uint32_t>(c - 'A') + 10;
		} else {
			return false;
		}
		value = value * 16 + digit;
	}
	result = value;
	return true;
}

vector<YugabyteHashRange> YugabyteHashRanges::FromTabletBounds(const vector<std::pair<string, string>> &tablet_bounds,
                                                               idx_t num_tablets) {
	if (tablet_bounds.empty() || tablet_bounds.size() != num_tablets) {
		return vector<YugabyteHashRange>();
	}
	// the end of a tablet is exclusive: it is the first hash code of the next tablet
	vector<std::pair<uint32_t, uint32_t>> bounds;
	for (auto &tablet : tablet_bounds) {
		uint32_t start;
		uint32_t end;
		if (!ParseHashBound(tablet.first, 0, start) || !ParseHashBound(tablet.second, HASH_CODE_COUNT, end)) {
			return vector<YugabyteHashRange>();
		}
		bounds.emplace_back(start, end);
	}
	std::sort(bounds.begin(), bounds.end());

	vector<YugabyteHashRange> result;
	uint32_t expected_start = 0;
	for (auto &bound : bounds) {
		if (bound.first != expected_start || bound.second <= bound.first) {
			return vector<YugabyteHashRange>();
		}
		YugabyteHashRange range;
		range.first_hash_code = bound.first;
		range.last_hash_code = bound.second - 1;
		result.push_back(range);
		expected_start = bound.second;
	}
	if (expected_start != HASH_CODE_COUNT) {
		return vector<YugabyteHashRange>();
	}
	return result;
}

vector<YugabyteHashRange> YugabyteHashRanges::Split(const vector<YugabyteHashRange> &ranges, idx_t parts) {
	parts = MaxValue<idx_t>(parts, 1);
	vector<YugabyteHashRange> result;
	for (auto &range : ranges) {
		uint64_t width = static_cast<uint64_t>(range.last_hash_code) - range.first_hash_code + 1;
		uint64_t range_parts = MinValue<uint64_t>(parts, width);
		for (uint64_t i = 0; i < range_parts; i++) {
			YugabyteHashRange part;
			part.first_hash_code = range.first_hash_code + static_cast<uint32_t>(width * i / range_parts);
			part.last_hash_code = range.first_hash_code + static_cast<uint32_t>(width * (i + 1) / range_parts) - 1;
			result.push_back(part);
		}
	}
	return result;
}

} // namespace duckdb
