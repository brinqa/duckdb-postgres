//===----------------------------------------------------------------------===//
//                         DuckDB
//
// postgres_scanner.hpp
//
//
//===----------------------------------------------------------------------===//

#pragma once

#include "duckdb.hpp"
#include "postgres_utils.hpp"
#include "postgres_connection.hpp"
#include "postgres_parameters.hpp"
#include "storage/postgres_connection_pool.hpp"
#include "yugabyte_hash_ranges.hpp"

namespace duckdb {
class PostgresCatalog;
struct PostgresLocalState;
struct PostgresGlobalState;
class PostgresTransaction;

struct PostgresBindData : public FunctionData {
	static constexpr const idx_t DEFAULT_PAGES_PER_TASK = 1000;

public:
	PostgresBindData(ClientContext &context);

	PostgresVersion version;
	string schema_name;
	string table_name;

	string catalog_name;
	QualifiedName qualified_table_name;

	// required for get_bind_info and only used there
	weak_ptr<ClientContext> context_ptr;

	string sql;
	PostgresParameters params;
	string limit;
	idx_t pages_approx = 0;

	vector<PostgresType> postgres_types;
	vector<string> names;
	vector<LogicalType> types;

	idx_t pages_per_task = DEFAULT_PAGES_PER_TASK;
	string dsn;
	string attach_path;

	bool requires_materialization = true;
	bool can_use_main_thread = true;
	bool read_only = true;
	bool emit_ctid = false;
	bool use_transaction = true;
	bool use_text_protocol = false;
	idx_t max_threads = 1;
	PostgresTypeConfig type_config;

	idx_t yb_num_tablets = 0;
	idx_t yb_num_hash_key_columns = 0;
	vector<string> yb_hash_partition_columns;
	//! The hash range of every tablet, empty if YugabyteDB did not report the tablet bounds
	vector<YugabyteHashRange> yb_tablet_hash_ranges;
	//! The key range filter of every tablet of a range-sharded table, empty if the table cannot be split into key
	//! ranges
	vector<string> yb_range_task_filters;
	//! The hash ranges of the parallel scan tasks of a hash-sharded table, one task per range
	vector<YugabyteHashRange> yb_task_hash_ranges;
	//! The number of parallel scan tasks of a YugabyteDB table, 0 if the table is scanned by a single task
	idx_t yb_num_tasks = 0;

public:
	void SetTablePages(idx_t approx_num_pages);

	unique_ptr<FunctionData> Copy() const override {
		throw NotImplementedException("");
	}
	bool Equals(const FunctionData &other_p) const override {
		return false;
	}
};

class PostgresAttachFunction : public TableFunction {
public:
	PostgresAttachFunction();
};

class PostgresScanFunction : public TableFunction {
public:
	PostgresScanFunction();

	static void PrepareBind(PostgresVersion version, ClientContext &context, PostgresBindData &bind,
	                        int64_t approx_num_pages, optional_ptr<PostgresCatalog> pg_catalog);
};

class PostgresScanFunctionFilterPushdown : public TableFunction {
public:
	PostgresScanFunctionFilterPushdown();
};

class PostgresClearCacheFunction : public TableFunction {
public:
	PostgresClearCacheFunction();

	static void ClearCacheOnSetting(ClientContext &context, SetScope scope, Value &parameter);
	static void ClearPostgresCaches(ClientContext &context);
};

class PostgresQueryFunction : public TableFunction {
public:
	PostgresQueryFunction();
};

class PostgresExecuteFunction : public TableFunction {
public:
	PostgresExecuteFunction();
};

} // namespace duckdb
