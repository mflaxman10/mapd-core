/*
 * Copyright 2019 OmniSci, Inc.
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

#include "ThriftHandler/DBHandler.h"
#include "ThriftHandler/SystemValidator.h"

namespace system_validator {
std::string DistributedValidate::validate(
    query_state::QueryStateProxy query_state_proxy) const {
  std::ostringstream validate_result;
  std::set<std::pair<std::string, bool>> bad_objects;

  // grab local table info put it in a map for easier lookup
  std::map<int32_t, TTableMeta> m_table_meta;
  std::vector<TTableMeta> v_table_meta;
  // the caller (sql_execute) will take appropriate server locks
  // TODO(adb): revisit this assumption when per-database locking is in place
  mapd_handler_.get_tables_meta_impl(
      v_table_meta, query_state_proxy, session_info_, /*with_table_locks=*/false);
  for (auto table_meta : v_table_meta) {
    m_table_meta.insert(std::pair<int32_t, TTableMeta>(table_meta.table_id, table_meta));
  }

  // grab all remote table info
  auto session = session_info_.get_session_id();
  std::vector<std::vector<TTableMeta>> vv_leaf_table_meta =
      leaf_aggregator_.get_leaf_tables_meta(session);
  std::vector<std::map<int32_t, TTableMeta>> vm_leaf_table_meta;
  // place them in vector of maps
  for (auto v_leaf_table_meta : vv_leaf_table_meta) {
    std::map<int32_t, TTableMeta> m_leaf_table_meta;
    for (auto leaf_table_meta : v_leaf_table_meta) {
      m_leaf_table_meta.insert(
          std::pair<int32_t, TTableMeta>(leaf_table_meta.table_id, leaf_table_meta));
    }
    vm_leaf_table_meta.push_back(m_leaf_table_meta);
  }

  // check total table count
  size_t leaf_indx = 0;
  bool found_issue = false;
  for (auto v_leaf_table_meta : vv_leaf_table_meta) {
    if (v_leaf_table_meta.size() != v_table_meta.size()) {
      if (!found_issue) {
        found_issue = true;
        validate_result << " Node          Table Count " << std::endl;
        validate_result << " ===========   =========== " << std::endl;
        validate_result << " Aggregator     " << v_table_meta.size() << std::endl;
      }
      validate_result << " Leaf " << leaf_indx << "         " << v_leaf_table_meta.size()
                      << std::endl;
    }
    leaf_indx++;
  }

  // check table details match - Aggregator to leaves
  for (auto table_meta : v_table_meta) {
    TTableDetails table_details;

    bool columns_fetched = false;
    for (size_t leaf_indx = 0; leaf_indx < vv_leaf_table_meta.size(); leaf_indx++) {
      auto leaf_table_meta_it = vm_leaf_table_meta[leaf_indx].find(table_meta.table_id);
      if (leaf_table_meta_it == vm_leaf_table_meta[leaf_indx].end()) {
        validate_result << "No matching table on Leaf " << leaf_indx << " for"
                        << std::string{table_meta.is_view ? "VIEW " : "TABLE "}
                        << table_meta.table_name << " table id " << table_meta.table_id
                        << std::endl;
        if (is_repair_type_remove_) {
          bad_objects.insert(make_pair(table_meta.table_name, table_meta.is_view));
        }
        continue;
      }
      if (leaf_table_meta_it->second != table_meta) {
        validate_result << "Table details don't match on Leaf " << leaf_indx << " for "
                        << std::string{table_meta.is_view ? "VIEW " : "TABLE "}
                        << table_meta.table_name << " table id " << table_meta.table_id
                        << std::endl;
        if (is_repair_type_remove_) {
          bad_objects.insert(make_pair(table_meta.table_name, table_meta.is_view));
        }
        continue;
      }

      // everything claims to be ok lets look at columns
      if (!columns_fetched) {
        // grab column info for local table
        // Use internal API in order to avoid attempting to acquire ExecutorOuterLock
        // again
        mapd_handler_.get_internal_table_details(
            table_details, session, table_meta.table_name, false);
      }

      TTableDetails leaf_table_details = leaf_aggregator_.get_specific_leaf_table_details(
          leaf_indx, session, table_meta.table_name);
      columns_fetched = true;

      if (leaf_table_details != table_details) {
        validate_result << "Columns details don't match with Aggregator on Leaf "
                        << leaf_indx << " for "
                        << std::string{table_meta.is_view ? "VIEW " : "TABLE "}
                        << table_meta.table_name << " table id " << table_meta.table_id
                        << std::endl;
        if (is_repair_type_remove_) {
          bad_objects.insert(make_pair(table_meta.table_name, table_meta.is_view));
        }
      }
    }
  }

  // now account for case where extra table exist on Leaf
  leaf_indx = 0;
  for (auto v_leaf_table_meta : vv_leaf_table_meta) {
    for (auto leaf_table_meta : v_leaf_table_meta) {
      auto table_meta_it = m_table_meta.find(leaf_table_meta.table_id);
      if (table_meta_it == m_table_meta.end()) {
        validate_result << "No matching table on Aggregator for "
                        << std::string{leaf_table_meta.is_view ? "VIEW " : "TABLE "}
                        << leaf_table_meta.table_name << " table id "
                        << leaf_table_meta.table_id << " on leaf " << leaf_indx
                        << std::endl;
        if (is_repair_type_remove_) {
          bad_objects.insert(
              make_pair(leaf_table_meta.table_name, leaf_table_meta.is_view));
        }
        continue;
      }
    }
    leaf_indx++;
  }

  // Solution remove from leaves and aggregator if they exist there
  if (is_repair_type_remove_) {
    for (auto object : bad_objects) {
      validate_result << "Removing invalid "
                      << std::string{object.second ? "VIEW " : "TABLE "} << object.first
                      << std::endl;

      const auto td = cat_.getMetadataForTable(object.first, false);
      if (td) {
        cat_.dropTable(td);
      }
      // Drop object if it exists
      leaf_aggregator_.forwardQueryToLeaves(
          session_info_,
          "DROP " + std::string{object.second ? "VIEW " : "TABLE "} + " IF EXISTS " +
              object.first + ";");
    }
  }

  const auto epoch_validation_result = validateEpochs(v_table_meta);
  if (!epoch_validation_result.empty()) {
    validate_result << epoch_validation_result;
  }

  if (validate_result.str().length() > 0) {
    return validate_result.str();
  } else {
    return "Cluster OK";
  }
}

std::string DistributedValidate::validateEpochs(
    const std::vector<TTableMeta>& table_meta_vector) const {
  std::ostringstream validation_result;
  for (const auto& table_meta : table_meta_vector) {
    auto table = cat_.getMetadataForTable(table_meta.table_id, false);
    if (should_validate_epoch(table)) {
      const auto table_epochs = leaf_aggregator_.getLeafTableEpochs(
          session_info_, session_info_.getCatalog().getDatabaseId(), table_meta.table_id);
      validation_result << validate_table_epochs(
          table_epochs, table_meta.table_name, true);
    }
  }
  return validation_result.str();
}
}  // namespace system_validator
