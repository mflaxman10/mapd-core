/*
 * Copyright 2022 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#if defined(HAVE_DISTRIBUTED_5_0)

#include "ClusterTester.h"
#include <csignal>
#include <iostream>
#include <sstream>
#include "Catalog/Catalog.h"
#include "Catalog/SysCatalog.h"
#include "QueryRunner/QueryRunner.h"

using QR = QueryRunner::QueryRunner;
using DQR = QueryRunner::DistributedQueryRunner;

const std::string ClusterTester::conf_file_name_prefix("unittest_dist50");
const std::string ClusterTester::data_dir_base("../data.unittest.dist.5_0/");
const std::string ClusterTester::executable_name("../bin/heavydb");

ClusterTester::~ClusterTester() {
  if (node_procs.size() > 0) {
    for (unsigned node_itr = 0; node_itr < node_ids.size() - 1; node_itr++) {
      if (node_procs[main][node_itr].pid > 0) {
        stop_node(main, node_itr);
      }
      if (node_procs[backup][node_itr].pid > 0) {
        stop_node(backup, node_itr);
      }
    }
  }
}

void Cluster::onMemberUpdated(const LeafHostInfo& host_info) {
  std::cerr << "DBHandler::update_leaf " << host_info.getNodeId() << " : "
            << host_info.getHost() << " : " << host_info.getPort() << " : " << std::endl;

  DQR* dqr = dynamic_cast<DQR*>(QR::get());

  try {
    auto& sys_cat = Catalog_Namespace::SysCatalog::instance();

    switch (host_info.getRole()) {
      case NodeRole::DbLeaf: {
        dqr->getLeafAggregator()->updateLeaves(host_info, {dqr->getSession()});
        break;
      }
      case NodeRole::String: {
        sys_cat.updateLeaf(host_info);
        sys_cat.updateLeaves(host_info);
        break;
      }
      case NodeRole::Aggregator:
      case NodeRole::Master: {
        break;  // No action needed, for now at least
      }
    }
  } catch (std::exception& e) {
    LOG(ERROR) << "Update leaf generated exception: " << e.what();
  }
}

void ClusterTester::init(bool dynamic, const std::string& base_path) {
  dynamic_ = dynamic;
  base_path_ = base_path;
  node_proc_t cluster_procs(node_ids.size());
  //  for (auto& cluster_proc : cluster_procs) {
  //    cluster_proc.pid = -1;
  //  }
  node_procs.push_back(cluster_procs);
  node_procs.push_back(cluster_procs);
}

std::string ClusterTester::get_node_id(unsigned index) {
  std::string returns;

  return returns;
}

bool ClusterTester::validate_cluster_arg(boost::program_options::variables_map& vm) {
  if (vm.count("cluster") > 0) {
    std::string cluster_arg = vm["cluster"].as<std::string>();
    if ("static" == cluster_arg || "dynamic" == cluster_arg) {
      return true;
    } else {
      LOG(ERROR) << "cluster argument can onlu be static or dynamic" << std::endl;
    }
  }

  return false;
}

bool ClusterTester::is_dynamic(boost::program_options::variables_map& vm) {
  auto cluster_arg = vm["cluster"].as<std::string>();
  bool returns = ("dynamic" == cluster_arg);

  return returns;
}

bool ClusterTester::should_fail() {
  //  return true;

  float rand = float(std::rand()) / float(RAND_MAX);
  bool returns = (rand <= failure_probability);

  return returns;
}

std::string ClusterTester::to_string(run_type type) {
  std::string returns;

  switch (type) {
    case main:
      returns = "main";
      break;
    case backup:
      returns = "backup";
      break;
  }
  return returns;
}

void ClusterTester::fail_randomly(const std::string& query) {
  // TODO Enable fully before release
  //  static bool failed_once = false;
  // constexpr unsigned fail_node = 1;  //  TODO Fix this

  static unsigned next_node_to_fail = 0;
  static unsigned failed_count = 0;

  if (dynamic_ && Cluster::instance()->memberStarted()) {
    int cluster_to_fail_i = -1, node_to_fail = -1;
    if (should_fail()) {
      unsigned active_count = 0;
      for (unsigned cluster_itr = 0; cluster_itr < 2; cluster_itr++) {
        for (unsigned node_itr = 0; node_itr < node_procs[cluster_itr].size();
             node_itr++) {
          if (node_procs[cluster_itr][node_itr].active) {
            active_count++;
          }
          if (active_count > next_node_to_fail) {
            cluster_to_fail_i = cluster_itr;
            node_to_fail = node_itr;
            goto break_actives_loop;
          }
        }
      }
    break_actives_loop:

      if (failed_count < failed_count_max) {
        failed_count++;
        run_type cluster_to_fail = run_type(cluster_to_fail_i);
        std::cout << "Failing " << query << std::endl;
        std::cout << "Failing " << to_string(cluster_to_fail) << ":"
                  << node_ids[node_to_fail] << std::endl;
        stop_node(cluster_to_fail, node_to_fail);
        sleep(2);
        start_node(cluster_to_fail,
                   node_to_fail,
                   false);  // It should be waiting once it starts
        sleep(10);
        cluster.waitAllLeaves();

        run_type cluster_to_start = (main == cluster_to_fail ? backup : main);
        // It should have transitioned from wait to active state
        node_procs[cluster_to_start][node_to_fail].active = true;
      }
    }
    next_node_to_fail = (next_node_to_fail + 1) %
                        (node_ids.size() - 1);  // aggs are not failed & counted, hence -1
  }
}

std::string ClusterTester::get_conf_file_name(run_type cluster_index) {
  std::string returns = base_path_ + "/" + conf_file_name_prefix;
  returns += "_";
  returns += std::to_string(cluster_index);

  return returns;
}

std::string ClusterTester::generate_cluster_config(unsigned cluster_index) {
  std::stringstream returns;
  returns << "{" << std::endl
          << "  \"dynamic\": " << (dynamic_ ? "true" : "false") << "," << std::endl
          << "  \"hostnames\": [" << std::endl
          << "    \"localhost\"" << std::endl
          << "  ]," << std::endl
          << "  \"stringDictionary\": {" << std::endl
          << "    \"node-id\" : \"" << node_ids[0] << "\"," << std::endl
          << "    \"port\" : " << get_node_port(cluster_index, 0) << "," << std::endl
          << "    \"data\" : \"../data.unittest.dist.5_0/host0.sd0\"," << std::endl
          << "    \"hostname\": \"localhost\"," << std::endl
          << "    \"cache-string-hash\": false" << std::endl
          << "  }," << std::endl
          << "  \"leaves\": [" << std::endl
          << "    {" << std::endl
          << "       \"node-id\" : \"" << node_ids[1] << "\"," << std::endl
          << "       \"port\" : " << get_node_port(cluster_index, 1) << "," << std::endl
          << "       \"hostname\" : \"localhost\"," << std::endl
          << "       \"data\" : \"../data.unittest.dist.5_0/host0.leaf0\"" << std::endl
          << "    }," << std::endl
          << "    {" << std::endl
          << "       \"node-id\" : \"" << node_ids[2] << "\"," << std::endl
          << "       \"port\" : " << get_node_port(cluster_index, 2) << "," << std::endl
          << "       \"hostname\" : \"localhost\"," << std::endl
          << "       \"data\" : \"../data.unittest.dist.5_0/host0.leaf1\"" << std::endl
          << "    }" << std::endl
          << "  ]," << std::endl
          << "  \"aggregator\" : {" << std::endl
          << "    \"node-id\" : \"" << node_ids[3] << "\"," << std::endl
          << "    \"port\" : " << get_node_port(cluster_index, 3) << "," << std::endl
          << "    \"hostname\" : \"localhost\"," << std::endl
          << "    \"data\" : \"../data.unittest.dist.5_0/host0.agg0\"" << std::endl
          << "  }" << std::endl
          << "}" << std::endl;
  return returns.str();
}

void ClusterTester::start_cluster(run_type cluster_index) {
  auto conf = generate_cluster_config(cluster_index);
  save_config(cluster_index, conf);
  bool active = (main == cluster_index);
  start_node(cluster_index, 0, active);
  if (run_type::main == cluster_index && dynamic_) {
    // Make sure that this is bgger than,
    // It checks for a defefcts that kepts the socket open on startup failure
    // It prevented start of the node from then on
    sleep(Cluster::startup_timeout_sec + 10);
  }
  start_node(cluster_index, 1, active);
  start_node(cluster_index, 2, active);
  // start_node(cluster_index, 3);
  sleep(10);
}

void ClusterTester::save_config(run_type cluster_index, const std::string& conf) {
  std::string conf_file_name = get_conf_file_name(cluster_index);
  std::ofstream conf_file;
  conf_file.open(conf_file_name);
  conf_file << conf;
  conf_file.close();
}

int execv_wrapper(const char* pathname, char* const argv[], char* const envp[]) {
  //  std::cout << pathname << " ";
  for (unsigned n = 0; argv[n] != nullptr; n++) {
    std::cout << " " << argv[n];
  }
  std::cout << std::endl;
  return execv(pathname, argv);
}

void ClusterTester::start_node(run_type cluster_index, unsigned node_index, bool active) {
  std::string config("--config");
  std::string config_file("../../mapd.dist.new.conf");
  std::string nodeIds("--node_id");
  std::string cluster("--cluster_topology");
  std::string conf_file_name(get_conf_file_name(cluster_index));

  auto pid = fork();
  if (pid == 0) {
    char* const argv[] = {(char*)executable_name.c_str(),
                          (char*)config.c_str(),
                          (char*)config_file.c_str(),
                          (char*)nodeIds.c_str(),
                          (char*)node_ids[node_index].c_str(),
                          (char*)cluster.c_str(),
                          (char*)conf_file_name.c_str(),
                          NULL};
    char* const envp[] = {NULL};
    execv_wrapper(executable_name.c_str(), argv, envp);
  } else {
    std::cout << "Started: " << pid << std::endl;
    auto& node_proc = node_procs[cluster_index][node_index];
    node_proc.pid = pid;
    node_proc.active = active;
  }
}

void ClusterTester::stop_node(run_type cluster_index, unsigned node_index) {
  auto pid = node_procs[cluster_index][node_index].pid;
  if (pid > 0) {
    kill(pid, SIGINT);
  }
  node_procs[cluster_index][node_index].pid = -1;
  node_procs[cluster_index][node_index].active = false;
}

unsigned ClusterTester::get_node_port(unsigned cluster_index_req, unsigned node_index) {
  // agg is at index 3, and will not have a different port
  // This is needed so that we have a common node/port between clusters
  // in order for the nodes to discover each other
  auto cluster_index = (3 == node_index ? 0 : cluster_index_req);
  auto base_port = min_port + cluster_index * cluster_port_range;
  unsigned returns = base_port + node_index * node_port_range;

  return returns;
}

#endif
