/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.h
 * @author
 *
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#ifndef CLUSTER_TESTER_H
#define CLUSTER_TESTER_H

#if defined(HAVE_DISTRIBUTED_5_0)

#include <sys/types.h>
#include <boost/any.hpp>
#include <boost/program_options.hpp>
#include <fstream>
#include "Distributed/ee/Cluster.h"

class Cluster : public Distributed::Cluster {
 protected:
  void onMemberUpdated(const LeafHostInfo& host_info) override;
};

class ClusterTester {
 public:
  virtual ~ClusterTester();
  enum run_type { main = 0, backup = 1 };
  void init(bool dynamic, const std::string& base_path);
  void start_cluster(run_type cluster_index);
  void stop_node(run_type cluster_index, unsigned node_index);
  void start_node(run_type cluster_index, unsigned node_index, bool active);
  Cluster cluster;
  static bool validate_cluster_arg(boost::program_options::variables_map& vm);
  static bool is_dynamic(boost::program_options::variables_map& vm);
  std::string get_conf_file_name(run_type cluster_index);
  void fail_randomly(const std::string& query);
  std::string to_string(run_type type);

 protected:
  static constexpr unsigned min_port = 10000;
  static constexpr unsigned cluster_port_range = 200;
  static constexpr unsigned node_port_range = 10;
  // In percentage it is % 0.5, keep it low otherwise the execution
  // time gets excessive quickly
  static constexpr float failure_probability = 0.01;
  static constexpr unsigned failed_count_max = 200;  // Limits the node fialure count
  static constexpr unsigned leaf0_idx = 0;
  static constexpr unsigned leaf1_idx = 1;
  static constexpr unsigned leaf2_idx = 2;

  bool should_fail();

  bool dynamic_ = false;
  std::string base_path_;
  std::string generate_cluster_config(unsigned cluster_index);
  static unsigned get_node_port(unsigned cluster_index, unsigned node_index);
  void save_config(run_type cluster_index, const std::string& conf);
  static const std::string conf_file_name_prefix;
  static const std::string data_dir_base;
  static const std::string executable_name;

  std::string get_node_id(unsigned index);
  std::vector<std::string> node_ids = {"host0.sd0",
                                       "host0.leaf0",
                                       "host0.leaf1",
                                       "host0.agg0"};
  class node_proc {
   public:
    explicit node_proc() {
      pid = -1;
      active = false;
    }
    pid_t pid;
    bool active;
  };

  using node_proc_t = std::vector<node_proc>;
  using node_procs_t = std::vector<node_proc_t>;
  node_procs_t node_procs;
};

#endif
#endif
