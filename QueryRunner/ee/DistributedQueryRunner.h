#include "../QueryRunner.h"

class DistributedQueryRunner : public QueryRunner {
 public:
  static std::unique_ptr<QueryRunner> init(
      const char* db_path,
      const std::string& user,
      const std::string& pass,
      const std::string& db_name,
      const std::vector<LeafHostInfo>& string_servers,
      const std::vector<LeafHostInfo>& leaf_servers,
      bool uses_gpus,
      const size_t reserved_gpu_mem,
      const bool create_user,
      const bool create_db) {
    return std::unique_ptr<DistributedQueryRunner>(
        new DistributedQueryRunner(db_path,
                                   user,
                                   pass,
                                   db_name,
                                   string_servers,
                                   leaf_servers,
                                   uses_gpus,
                                   reserved_gpu_mem,
                                   create_user,
                                   create_db));
  }

  void clearGpuMemory() const override;
  void clearCpuMemory() const override;

  void runDDLStatement(const std::string&) override;
  std::shared_ptr<ResultSet> runSQL(const std::string& query_str,
                                    const ExecutorDeviceType device_type,
                                    const bool hoist_literals = true,
                                    const bool allow_loop_joins = true) override;
  std::shared_ptr<ExecutionResult> runSelectQuery(const std::string& query_str,
                                                  CompilationOptions co,
                                                  ExecutionOptions eo) override;
  ExecutionResult runSelectQuery(const std::string& query_str,
                                 const ExecutorDeviceType device_type,
                                 const bool hoist_literals,
                                 const bool allow_loop_joins,
                                 const bool just_explain = false) override;
  void runImport(Parser::CopyTableStmt* import_stmt) override;
  std::unique_ptr<import_export::Loader> getLoader(
      const TableDescriptor* td) const override;
  std::shared_ptr<ResultSet> getCalcitePlan(const std::string& query_str,
                                            bool enable_watchdog,
                                            bool is_explain_as_json_str,
                                            bool is_explain_detailed) const override;

  LeafAggregator* getLeafAggregator() const { return leaf_aggregator_.get(); }

 protected:
  DistributedQueryRunner(const char* db_path,
                         const std::string& user_name,
                         const std::string& passwd,
                         const std::string& db_name,
                         const std::vector<LeafHostInfo>& string_servers,
                         const std::vector<LeafHostInfo>& leaf_servers,
                         bool uses_gpus,
                         const size_t reserved_gpu_mem,
                         const bool create_user,
                         const bool create_db);

 private:
  std::unique_ptr<LeafAggregator> leaf_aggregator_;
};
