#include "yugabyte_range_splits.hpp"

#include "duckdb/common/string_util.hpp"
#include "duckdb/parser/keyword_helper.hpp"

namespace duckdb {

static const char *const SPLIT_CLAUSE_PREFIX = "SPLIT AT VALUES (";
static const char *const MIN_VALUE = "MINVALUE";

//! The key types whose order in YugabyteDB is the order of a SQL comparison
enum class YugabyteKeyKind { INTEGER, DATE, TIMESTAMP, UNSUPPORTED };

static YugabyteKeyKind GetKeyKind(const string &type_name) {
	if (type_name == "int2" || type_name == "int4" || type_name == "int8") {
		return YugabyteKeyKind::INTEGER;
	}
	if (type_name == "date") {
		return YugabyteKeyKind::DATE;
	}
	if (type_name == "timestamp") {
		return YugabyteKeyKind::TIMESTAMP;
	}
	return YugabyteKeyKind::UNSUPPORTED;
}

//! Reads the next value of a tuple of the split clause, a quoted string or a word up to the next separator
static bool ReadSplitValue(const string &text, idx_t &pos, string &value) {
	idx_t start = pos;
	if (pos < text.size() && text[pos] == '\'') {
		pos++;
		while (pos < text.size()) {
			if (text[pos] == '\'') {
				if (pos + 1 < text.size() && text[pos + 1] == '\'') {
					pos += 2;
					continue;
				}
				break;
			}
			pos++;
		}
		if (pos >= text.size()) {
			return false;
		}
		pos++;
	} else {
		while (pos < text.size() && text[pos] != ',' && text[pos] != ')' && text[pos] != ' ') {
			pos++;
		}
	}
	value = text.substr(start, pos - start);
	return !value.empty();
}

static void SkipSpaces(const string &text, idx_t &pos) {
	while (pos < text.size() && text[pos] == ' ') {
		pos++;
	}
}

//! Splits "SPLIT AT VALUES ((1, 'a'), (2))" into the values of its tuples. Returns false if the clause has another
//! form.
static bool ParseSplitClause(const string &clause, vector<vector<string>> &tuples) {
	string prefix = SPLIT_CLAUSE_PREFIX;
	if (!StringUtil::StartsWith(clause, prefix) || clause.back() != ')') {
		return false;
	}
	// the text between the parentheses of the clause
	string text = clause.substr(prefix.size(), clause.size() - prefix.size() - 1);
	idx_t pos = 0;
	while (true) {
		SkipSpaces(text, pos);
		if (pos >= text.size() || text[pos] != '(') {
			return false;
		}
		pos++;
		vector<string> tuple;
		while (true) {
			SkipSpaces(text, pos);
			string value;
			if (!ReadSplitValue(text, pos, value)) {
				return false;
			}
			tuple.push_back(std::move(value));
			SkipSpaces(text, pos);
			if (pos >= text.size()) {
				return false;
			}
			char separator = text[pos++];
			if (separator == ')') {
				break;
			}
			if (separator != ',') {
				return false;
			}
		}
		tuples.push_back(std::move(tuple));
		SkipSpaces(text, pos);
		if (pos >= text.size()) {
			return true;
		}
		if (text[pos++] != ',') {
			return false;
		}
	}
}

static bool IsDigits(const string &text, idx_t start, idx_t count) {
	if (start + count > text.size()) {
		return false;
	}
	for (idx_t i = start; i < start + count; i++) {
		if (text[i] < '0' || text[i] > '9') {
			return false;
		}
	}
	return true;
}

//! Checks that a value has the plain form that the order of YugabyteDB and the order of a SQL comparison share
static bool IsSupportedValue(YugabyteKeyKind kind, const string &value) {
	if (kind == YugabyteKeyKind::INTEGER) {
		idx_t digits_start = (!value.empty() && value[0] == '-') ? 1 : 0;
		bool plain_integer = value.size() > digits_start && value.size() - digits_start <= 18;
		return plain_integer && IsDigits(value, digits_start, value.size() - digits_start);
	}
	if (value.size() < 2 || value.front() != '\'' || value.back() != '\'') {
		return false;
	}
	string text = value.substr(1, value.size() - 2);
	// yyyy-mm-dd
	bool is_date = text.size() >= 10 && IsDigits(text, 0, 4) && text[4] == '-' && IsDigits(text, 5, 2) &&
	               text[7] == '-' && IsDigits(text, 8, 2);
	if (!is_date) {
		return false;
	}
	if (kind == YugabyteKeyKind::DATE) {
		return text.size() == 10;
	}
	// yyyy-mm-dd hh:mm:ss with optional fractional seconds
	bool is_time = text.size() >= 19 && text[10] == ' ' && IsDigits(text, 11, 2) && text[13] == ':' &&
	               IsDigits(text, 14, 2) && text[16] == ':' && IsDigits(text, 17, 2);
	if (!is_time) {
		return false;
	}
	if (text.size() == 19) {
		return true;
	}
	return text[19] == '.' && text.size() > 20 && IsDigits(text, 20, text.size() - 20);
}

//! Compares two supported values of a key column
static int CompareValues(YugabyteKeyKind kind, const string &left, const string &right) {
	if (kind == YugabyteKeyKind::INTEGER) {
		int64_t left_value = std::stoll(left);
		int64_t right_value = std::stoll(right);
		return left_value < right_value ? -1 : (left_value > right_value ? 1 : 0);
	}
	// dates and timestamps print with a fixed width, so they sort as text
	return left.compare(right);
}

//! Compares two split points. A split point with fewer values continues with the lowest possible values, so it is
//! lower than a split point that has the same values and more.
static int CompareSplitPoints(const vector<YugabyteKeyKind> &kinds, const vector<string> &left,
                              const vector<string> &right) {
	idx_t common = MinValue<idx_t>(left.size(), right.size());
	for (idx_t i = 0; i < common; i++) {
		int comparison = CompareValues(kinds[i], left[i], right[i]);
		if (comparison != 0) {
			return comparison;
		}
	}
	if (left.size() == right.size()) {
		return 0;
	}
	return left.size() < right.size() ? -1 : 1;
}

//! Writes the comparison of the first columns of the key with the values of a split point, e.g. ("a", "b") >= (1, 2)
static string WriteSplitComparison(const vector<YugabytePrimaryKeyColumn> &primary_key,
                                   const vector<string> &split_point, const string &comparison_operator) {
	string columns;
	string values;
	for (idx_t i = 0; i < split_point.size(); i++) {
		if (i > 0) {
			columns += ", ";
			values += ", ";
		}
		columns += KeywordHelper::WriteQuoted(primary_key[i].name, '"');
		values += split_point[i];
	}
	return "(" + columns + ") " + comparison_operator + " (" + values + ")";
}

vector<string> YugabyteRangeSplits::BuildTaskFilters(const vector<YugabytePrimaryKeyColumn> &primary_key,
                                                     const string &split_clause) {
	vector<YugabyteKeyKind> kinds;
	for (auto &column : primary_key) {
		auto kind = GetKeyKind(column.type_name);
		if (column.descending || kind == YugabyteKeyKind::UNSUPPORTED) {
			return vector<string>();
		}
		kinds.push_back(kind);
	}
	if (kinds.empty()) {
		return vector<string>();
	}

	vector<vector<string>> split_points;
	if (!ParseSplitClause(split_clause, split_points)) {
		return vector<string>();
	}
	for (auto &split_point : split_points) {
		// the lowest possible values at the end of a split point are the same as leaving them out
		while (!split_point.empty() && split_point.back() == MIN_VALUE) {
			split_point.pop_back();
		}
		if (split_point.empty() || split_point.size() > kinds.size()) {
			return vector<string>();
		}
		for (idx_t i = 0; i < split_point.size(); i++) {
			if (!IsSupportedValue(kinds[i], split_point[i])) {
				return vector<string>();
			}
		}
	}
	if (split_points.empty()) {
		return vector<string>();
	}
	// the tasks only read every row once if the split points increase
	for (idx_t i = 1; i < split_points.size(); i++) {
		if (CompareSplitPoints(kinds, split_points[i - 1], split_points[i]) >= 0) {
			return vector<string>();
		}
	}

	vector<string> filters;
	for (idx_t task = 0; task <= split_points.size(); task++) {
		string filter;
		if (task > 0) {
			filter = WriteSplitComparison(primary_key, split_points[task - 1], ">=");
		}
		if (task < split_points.size()) {
			if (!filter.empty()) {
				filter += " AND ";
			}
			filter += WriteSplitComparison(primary_key, split_points[task], "<");
		}
		filters.push_back(std::move(filter));
	}
	return filters;
}

} // namespace duckdb
