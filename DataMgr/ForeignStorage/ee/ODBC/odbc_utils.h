/*
 * Copyright 2020 OmniSci, Inc.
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

#pragma once
#include <list>
#include "Catalog/CatalogFwd.h"
#include "Catalog/ee/UserMapping.h"
#include "DataMgr/ForeignStorage/ForeignStorageException.h"
#include "Shared/sqltypes.h"

namespace foreign_storage {

class OdbcDriversConfigException : public ForeignStorageException {
 public:
  OdbcDriversConfigException(const std::string& error_message)
      : ForeignStorageException(error_message) {}
};

struct RemoteData {
  int8_t* data_ptr;
  std::vector<std::optional<size_t>> null_or_strlen;

  // Note: odbc_base_type holds the integral value corresponding to
  // the underlying odbc type.  In the ODBC API this is defined
  // as a SQLSMALLINT. As this level of abstraction doesn't have
  // access to the ODBC macros its defined as a int16_t
  int16_t odbc_base_type;
};

using ResultSetProcessor = std::function<
    void(size_t num_rows, size_t data_size, size_t row_offset, RemoteData& remote_data)>;

// struct to describe remote db columns
// in terms of omnisci sql types
// Means the ODBC sql types are not
// exposed out of odbc_utils.cpp

struct RemoteColumnDescription {
  SQLTypes omnisci_type;
  int32_t decimal_digits;
  int32_t odbc_octet_transfer_size;
  std::string omnisci_type_name;
  std::string column_name;
  int omnisci_column_id;

  // To support type coercion, it's
  // necessary  to record the base
  // odbc type.
  int32_t odbc_base_type;

 public:
  inline bool isMappingAllowed(const SQLTypeInfo& omnisci_typeinfo) {
    if (omnisci_typeinfo.get_type() != omnisci_type) {
      return false;
    }
    if (omnisci_type == SQLTypes::kTIMESTAMP) {
      if (omnisci_typeinfo.get_dimension() == 0) {
        return true;
      }
      int32_t to_precision;
      switch (decimal_digits) {
        case 1:
        case 2:
        case 3:
          to_precision = 3;
          break;
        case 4:
        case 5:
        case 6:
          to_precision = 6;
          break;
        case 7:
        case 8:
        case 9:
          to_precision = 9;
          break;
        default:
          return false;
      }
      return omnisci_typeinfo.get_dimension() == to_precision;
    }
    if (decimal_digits > omnisci_typeinfo.get_dimension()) {
      // TODO need to validate this approch for DECIMALS
      return false;
    }
    return true;
  }
};

struct ColumnRemoteData {
  RemoteColumnDescription remote_column_description;
  std::unique_ptr<int8_t[]> data_ptr;
  std::vector<std::optional<size_t>> null_or_strlen;
  size_t row_count;
};

int64_t temporal_conversion_utility(int8_t const* data_buffer_ptr,
                                    const SQLTypeInfo& sql_type_info);

std::string temporal_to_string(int8_t const* data_buffer_ptr,
                               const SQLTypeInfo& sql_type_info);

struct OdbcConnectionInfo {
  std::optional<std::string> data_source_name;
  std::optional<std::string> connection_string;
};

class OdbcConnection {
 public:
  static std::unique_ptr<OdbcConnection> create(
      const OdbcConnectionInfo& connection_info,
      const UserMapping* user_mapping = nullptr);
  virtual size_t getRecordCnt(const std::string& sql_select) = 0;
  virtual void getRemoteColumnDetailsValidateRemoteMetaData(
      std::string sql_command,
      std::list<ColumnDescriptor const*>& catalog_sqltypes,
      std::vector<foreign_storage::RemoteColumnDescription>& remote_column_details) = 0;

  virtual ~OdbcConnection() = 0;
  virtual void runSelectCmd(int64_t table_row_offset,
                            uint32_t num_rows_to_select,
                            const std::string& select_command,
                            const RemoteColumnDescription& remote_column_descriptor,
                            const ColumnDescriptor* column_descriptor,
                            const size_t buffer_byte_size,
                            ResultSetProcessor result_set_processor) = 0;
  virtual std::vector<ColumnRemoteData> runMultiColumnSelectCmd(
      const std::string& select_command,
      size_t row_count) = 0;
  virtual void runSql(const std::string& sql) = 0;

  // Set min, max and has_nulls on stats object if available, otherwise leave values as is
  virtual void getChunkStats(int64_t table_row_offset,
                             uint32_t num_rows_to_select,
                             const std::string& select_command,
                             const RemoteColumnDescription& remote_column_descriptor,
                             const ColumnDescriptor* column,
                             ChunkStats& stats) = 0;

  static std::set<std::string> getInstalledDrivers();

  static size_t max_buffer_resize_limit_;
};

bool is_decimal_odbc_type(int16_t sqltype);
}  // namespace foreign_storage
