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
#include "Catalog/ColumnDescriptor.h"
#include "Shared/sqltypes.h"

namespace foreign_storage {

// struct to describe remote db columns
// in terms of omnisci sql types
// Means the ODBC sql types are not
// exposed out of odbc_utils.cpp
struct RemoteColumnDescription {
  SQLTypes omnisci_type;
  size_t decimal_digits;
  size_t data_size;
  std::string_view omnisci_type_name;
  std::string column_name;
  inline bool isEquivalent(const SQLTypeInfo& omnisci_typeinfo) {
    return omnisci_typeinfo.get_type() == omnisci_type;
  }
};

class OdbcConnection {
 public:
  static std::unique_ptr<OdbcConnection> create(const std::string& name);
  virtual size_t getRecordCnt(const std::string& sql_select) = 0;
  virtual void getRemoteColumnDetailsValidateRemoteMetaData(
      std::string sql_command,
      std::list<ColumnDescriptor const*>& catalog_sqltypes,
      std::vector<foreign_storage::RemoteColumnDescription>& remote_column_details) = 0;

  virtual ~OdbcConnection() = 0;
  virtual void runSelectCmd(int64_t table_row_offset,
                            uint32_t num_rows_to_select,
                            std::string selectCommand,
                            SQLTypes omnsci_column_type,
                            std::string remote_column_name,
                            int8_t* results) = 0;
};

}  // namespace foreign_storage
