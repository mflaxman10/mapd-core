#include "../QueryRunner.h"

#include "Calcite/Calcite.h"
#include "Catalog/Catalog.h"
#include "Catalog/DdlCommandExecutor.h"
#include "DistributedInsertConnector.h"
#include "DistributedLoader.h"
#include "LeafAggregator.h"
#include "Parser/ParserNode.h"
#include "Parser/ParserWrapper.h"
#include "QueryEngine/CalciteAdapter.h"
#include "QueryEngine/Descriptors/RelAlgExecutionDescriptor.h"
#include "gen-cpp/CalciteServer.h"

#include "QueryEngine/Execute.h"

extern bool g_enable_columnar_output;
extern double g_gpu_mem_limit_percent;
extern size_t g_leaf_count;

namespace {

TExecuteMode::type to_execute_mode(ExecutorDeviceType device_type) {
  switch (device_type) {
    case ExecutorDeviceType::GPU:
      return TExecuteMode::type::GPU;
    case ExecutorDeviceType::CPU:
      return TExecuteMode::type::CPU;
  }

  CHECK(false);
  return TExecuteMode::type::GPU;
}

}  // namespace

namespace QueryRunner {

DistributedQueryRunner::DistributedQueryRunner(
    const char* db_path,
    const std::string& user_name,
    const std::string& passwd,
    const std::string& db_name,
    const std::vector<LeafHostInfo>& string_servers,
    const std::vector<LeafHostInfo>& leaf_servers,
    bool uses_gpus,
    const size_t max_gpu_mem,
    const int reserved_gpu_mem,
    const bool create_user,
    const bool create_db)
    : QueryRunner(db_path,
                  user_name,
                  passwd,
                  db_name,
                  string_servers,
                  leaf_servers,
                  "",  // TODO: support UDF tests in distributed mode
                  uses_gpus,
                  max_gpu_mem,
                  reserved_gpu_mem,
                  create_user,
                  create_db) {
  CHECK(!leaf_servers.empty());

  g_leaf_count = leaf_servers.size();

  leaf_aggregator_ = std::make_unique<LeafAggregator>(leaf_servers);
  leaf_aggregator_->connect(*session_info_, user_name, passwd, db_name);
}

void DistributedQueryRunner::clearGpuMemory() const {
  CHECK(leaf_aggregator_);
  CHECK(session_info_);

  leaf_aggregator_->clear_leaf_gpu_memory(session_info_->get_session_id());
}

void DistributedQueryRunner::clearCpuMemory() const {
  CHECK(leaf_aggregator_);
  CHECK(session_info_);

  leaf_aggregator_->clear_leaf_cpu_memory(session_info_->get_session_id());
}

void DistributedQueryRunner::runDDLStatement(const std::string& stmt) {
  // Note that hoist literals currently has no effect in the distributed configuration
  runSQL(stmt, ExecutorDeviceType::CPU, true, true);
}

std::shared_ptr<ResultSet> DistributedQueryRunner::runSQL(
    const std::string& query_str_in,
    const ExecutorDeviceType device_type,
    const bool hoist_literals,
    const bool allow_loop_joins) {
  CHECK(session_info_);
  CHECK(leaf_aggregator_);
  CHECK(Catalog_Namespace::SysCatalog::instance().isAggregator());

  auto query_str = query_str_in;
  // First remove special chars
  boost::algorithm::trim_left_if(query_str, boost::algorithm::is_any_of("\n"));
  // Then remove spaces
  boost::algorithm::trim_left(query_str);

  auto query_state = create_query_state(session_info_, query_str);
  auto query_start_time_str = query_state->getQuerySubmittedTime();
  auto stdlog = STDLOG(query_state);

  try {
    ParserWrapper pw{query_str};
    ExplainInfo explain{query_str};

    leaf_aggregator_->set_execution_mode(session_info_->get_session_id(),
                                         to_execute_mode(device_type));

    if (explain.isOtherExplain()) {
      CHECK(false);  // not supported
      return nullptr;
    }

    const auto& cat = session_info_->getCatalog();
    auto calcite_mgr = cat.getCalciteMgr();
    const auto calciteQueryParsingOption =
        calcite_mgr->getCalciteQueryParsingOption(true, false, true, false);
    const auto calciteOptimizationOption =
        calcite_mgr->getCalciteOptimizationOption(false, g_enable_watchdog, {}, true);
    const auto query_ra = calcite_mgr->process(query_state->createQueryStateProxy(),
                                               pg_shim(query_str),
                                               calciteQueryParsingOption,
                                               calciteOptimizationOption);

    if (pw.getDMLType() == ParserWrapper::DMLType::Insert) {
      rapidjson::Document ddl_query;
      ddl_query.Parse(query_ra.plan_result);
      CHECK(ddl_query.HasMember("payload"));
      CHECK(ddl_query["payload"].IsObject());
      rapidjson::Value payload = ddl_query["payload"].GetObject();
      Parser::InsertValuesStmt insert_stmt(cat, payload);
      insert_stmt.leafs_connector_ =
          std::make_unique<Fragmenter_Namespace::DistributedInsertConnector>(
              leaf_aggregator_.get());
      insert_stmt.execute(*session_info_, false /* read only */);
      return nullptr;
    }

    if (pw.is_ddl) {
      std::unique_ptr<Parser::Stmt> stmt =
          Parser::create_stmt_for_json(query_ra.plan_result);

      if (pw.is_copy) {
        // COPY TABLE requires special execution handling via runImport()
        const auto import_stmt = dynamic_cast<Parser::CopyTableStmt*>(stmt.get());
        if (import_stmt) {
          runImport(import_stmt);
          return nullptr;
        }
      }

      DdlCommandExecutor executor =
          DdlCommandExecutor(query_ra.plan_result, session_info_);
      if (stmt) {
        Parser::execute_stmt_for_json(
            query_ra.plan_result, session_info_, false /* read only */);
      } else {
        // handle cases not supported/implemented in ParserNode
        executor.execute(false);
      }
      auto execution_details = executor.getDistributedExecutionDetails();
      if (execution_details.execution_location == ExecutionLocation::ALL_NODES ||
          execution_details.execution_location == ExecutionLocation::LEAVES_ONLY) {
        leaf_aggregator_->forwardQueryToLeaves(*session_info_, query_str);
      }
      return nullptr;
    }

    ExecutionOptions eo = {g_enable_columnar_output,
                           false,
                           true,
                           false,
                           allow_loop_joins,
                           false,
                           false,
                           false,
                           false,
                           10000,
                           false,
                           false,
                           g_gpu_mem_limit_percent,
                           false};

    auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID);
    const auto result = leaf_aggregator_->execute(executor.get(),
                                                  *session_info_,
                                                  query_ra.plan_result,
                                                  query_str,
                                                  query_start_time_str,
                                                  eo,
                                                  pw.isUpdateDelete());
    return result.rs;

  } catch (apache::thrift::TException& e) {
    throw std::runtime_error(e.what());
  }
}

std::shared_ptr<ExecutionResult> DistributedQueryRunner::runSelectQuery(
    const std::string& query_str,
    CompilationOptions co,
    ExecutionOptions eo) {
  throw std::runtime_error(
      "QueryRunner::runSelectQuery is not currently supported in distributed mode. Use "
      "::runSQL instead.");
}

std::shared_ptr<ExecutionResult> DistributedQueryRunner::runSelectQuery(
    const std::string& query_str,
    const ExecutorDeviceType device_type,
    const bool hoist_literals,
    const bool allow_loop_joins,
    const bool just_explain) {
  throw std::runtime_error(
      "QueryRunner::runSelectQuery is not currently supported in distributed mode. Use "
      "::runSQL instead.");
}

void DistributedQueryRunner::runImport(Parser::CopyTableStmt* import_stmt) {
  CHECK(session_info_);
  CHECK(leaf_aggregator_);
  auto importer = [this](const Catalog_Namespace::Catalog& cat,
                         const TableDescriptor* td,
                         const std::string& file_path,
                         const import_export::CopyParams& copy_params) {
    return std::make_unique<import_export::Importer>(
        new DistributedLoader(*session_info_, td, leaf_aggregator_.get()),
        file_path,
        copy_params);
  };
  import_stmt->execute(*session_info_, false /*read only*/, importer);
  return;
}

std::unique_ptr<import_export::Loader> DistributedQueryRunner::getLoader(
    const TableDescriptor* td) const {
  CHECK(session_info_);
  CHECK(leaf_aggregator_);
  return std::make_unique<DistributedLoader>(*session_info_, td, leaf_aggregator_.get());
}

std::shared_ptr<ResultSet> DistributedQueryRunner::getCalcitePlan(
    const std::string& query_str,
    bool enable_watchdog,
    bool is_explain_as_json_str,
    bool is_explain_detailed) const {
  CHECK(leaf_aggregator_);
  CHECK(session_info_);
  const auto& cat = session_info_->getCatalog();
  auto query_state = create_query_state(session_info_, query_str);
  auto stdlog = STDLOG(query_state);

  std::shared_ptr<ResultSet> result;
  auto query_launch_task = std::make_shared<QueryDispatchQueue::Task>(
      [&cat,
       &query_str,
       &enable_watchdog,
       &is_explain_as_json_str,
       &is_explain_detailed,
       &query_state,
       &result,
       parent_thread_local_ids = logger::thread_local_ids()](const size_t worker_id) {
        logger::LocalIdsScopeGuard lisg = parent_thread_local_ids.setNewThreadId();
        auto executor = Executor::getExecutor(worker_id);
        auto calcite_mgr = cat.getCalciteMgr();
        // Calcite returns its plan as a form of `json_str` by default,
        // so we set `is_explain` to TRUE if `!is_explain_as_json_str`
        const auto calciteQueryParsingOption = calcite_mgr->getCalciteQueryParsingOption(
            true, !is_explain_as_json_str, false, is_explain_detailed);
        const auto calciteOptimizationOption =
            calcite_mgr->getCalciteOptimizationOption(false, enable_watchdog, {}, true);
        const auto query_ra = calcite_mgr
                                  ->process(query_state->createQueryStateProxy(),
                                            pg_shim(query_str),
                                            calciteQueryParsingOption,
                                            calciteOptimizationOption)
                                  .plan_result;
        result = std::make_shared<ResultSet>(query_ra);
        return result;
      });
  CHECK(dispatch_queue_);
  dispatch_queue_->submit(query_launch_task, /*is_update_delete=*/false);
  auto result_future = query_launch_task->get_future().share();
  result_future.get();
  CHECK(result);
  return result;
}

}  // namespace QueryRunner
