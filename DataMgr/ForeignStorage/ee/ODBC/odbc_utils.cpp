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

#include <sql.h>
#include <sqlext.h>
// Note this sqltypes is from the odbc include directory
// and should not ne mixed up with the omnisci shared/sqltypes.h
#include <sqltypes.h>
#include <string.h>
#include <boost/numeric/conversion/cast.hpp>
#include <boost/range/adaptor/indexed.hpp>
#include <map>
#include <sstream>
#include <string_view>
#include <tuple>
#include <vector>

#include "DataMgr/ForeignStorage/ForeignStorageException.h"
#include "odbc_utils.h"

using namespace std::literals::string_view_literals;

namespace {
using OdbcStatus = std::tuple<bool, std::string>;
// Forward declarations due to use of validate_return_code
class OdbcBaseHandle;
OdbcStatus validate_return_code(RETCODE rc, OdbcBaseHandle& handle);

/**
 * Base clase to manage the raw_handle for
 * all odbc handles.  An odbc raw handle will be required
 * in all ODBC api calls; the type of the handle will depend
 * on the call
 */
class OdbcBaseHandle {
 public:
  OdbcBaseHandle(SQLSMALLINT handle_type) : raw_handle_type_(handle_type) {}
  void* getRawHandle() { return raw_handle_; }

  SQLSMALLINT getType() const { return raw_handle_type_; }
  virtual ~OdbcBaseHandle() = 0;

 protected:
  SQLSMALLINT raw_handle_type_ = 0;
  void* raw_handle_ = nullptr;

 private:
  OdbcBaseHandle(const OdbcBaseHandle&) = delete;
  OdbcBaseHandle& operator=(const OdbcBaseHandle&) = delete;
};

OdbcBaseHandle::~OdbcBaseHandle() {
  auto [status, msg] =
      validate_return_code(SQLFreeHandle(raw_handle_type_, raw_handle_), *this);
  CHECK(status) << "Error in ~OdbcBaseHandle allocation [" << msg << "]";
}

// Two utility functions to process the return status
// from an ODBC call
std::string get_sql_details(SQLSMALLINT handle_type, void* raw_handle) {
  std::string state(SQL_SQLSTATE_SIZE, '\0');
  std::string details(SQL_MAX_MESSAGE_LENGTH, '\0');

  std::stringstream msg;

  SQLSMALLINT i = 1;
  SQLSMALLINT length;
  SQLINTEGER sqlcode = 0;
  while (SQLGetDiagRec(handle_type,
                       raw_handle,
                       i++,
                       reinterpret_cast<SQLCHAR*>(&state[0]),
                       &sqlcode,
                       reinterpret_cast<SQLCHAR*>(&details[0]),
                       SQL_MAX_MESSAGE_LENGTH + 1,
                       &length) == SQL_SUCCESS) {
    state.resize(strlen(state.c_str()));
    details.resize(strlen(details.c_str()));
    msg << " [Odbc error SQLSTATE = [" << state << "]. Native Error Code = [" << sqlcode
        << "]. Details:\"" << details << "\"]";
  }
  return msg.str();
}

OdbcStatus validate_return_code(RETCODE odbc_status, OdbcBaseHandle& handle) {
  if (SQL_SUCCEEDED(odbc_status)) {
    if (odbc_status == SQL_SUCCESS_WITH_INFO) {
      return {true, get_sql_details(handle.getType(), handle.getRawHandle())};
    }
    return {true, ""};
  }
  std::stringstream err_msg;
  err_msg << "Error: recieved code [" << odbc_status << "]. Expected [" << SQL_SUCCESS
          << "] or [" << SQL_SUCCESS_WITH_INFO << "]";
  // Error message contains the number for odbc_status.
  // The case statment simply provides the status name.
  switch (odbc_status) {
    case SQL_INVALID_HANDLE:
      err_msg << "\n:Type[SQL_INVALID HANDLE]";
      break;
    case SQL_ERROR:
      err_msg << "\n:Type[SQL_ERROR]";
      break;
    case SQL_NO_DATA_FOUND:
      err_msg << "\n:Type[SQL_NO_DATA_FOUND]";
      break;
    default:
      err_msg << "\n:Type[UNKNOWN]";
      break;
  }
  err_msg << get_sql_details(handle.getType(), handle.getRawHandle());
  return {false, err_msg.str()};
}

/*
 * Odbc handle classes.
 * Note - for error processing these classes log an error message
 * (to ensure the correct error location is recorded) and then throw
 * to allow the calling method to take appropriate action.
 */

class OdbcEnvironmentHandle : public OdbcBaseHandle {
  /*
   * The Environment handle is the first handle to be created.
   * It can be configured with a range of attributes
   * TODO - as different remote dbs are used the setting of the attibutes
   * may need to be configurable.
   */
 public:
  OdbcEnvironmentHandle() : OdbcBaseHandle(SQL_HANDLE_ENV) {
    SQLAllocHandle(raw_handle_type_, nullptr, &raw_handle_);
    auto [status, msg] = validate_return_code(
        SQLAllocHandle(raw_handle_type_, nullptr, &raw_handle_), *this);
    if (!status) {
      LOG(ERROR) << msg;
      throw foreign_storage::ForeignStorageException(
          "Error in OdbcEnvironmentHandle allocation");
    }

    std::tie(status, msg) = validate_return_code(SQLSetEnvAttr(getRawHandle(),
                                                               SQL_ATTR_ODBC_VERSION,
                                                               (SQLPOINTER)SQL_OV_ODBC3,
                                                               SQL_IS_UINTEGER),
                                                 *this);

    if (!status) {
      LOG(ERROR) << msg;
      throw foreign_storage::ForeignStorageException(msg);
    }
  }
};

class OdbcDatabaseHandle : public OdbcBaseHandle {
  /*
   * Usually the second handle created, the Database handle is used to manage the
   * connection to the remote db
   */
 public:
  OdbcDatabaseHandle(OdbcEnvironmentHandle& parent_environment_handle)
      : OdbcBaseHandle(SQL_HANDLE_DBC) {
    auto [status, msg] = validate_return_code(
        SQLAllocHandle(
            raw_handle_type_, parent_environment_handle.getRawHandle(), &raw_handle_),
        *this);
    if (!status) {
      LOG(ERROR) << msg;
      throw foreign_storage::ForeignStorageException(
          "Error in OdbcDatabaseHandle allocation");
    }
  }
  ~OdbcDatabaseHandle() {
    auto [status, msg] = validate_return_code(SQLDisconnect(raw_handle_), *this);
    if (!status) {
      LOG(ERROR) << "Error in ~OdbcDatabaseHandle allocation [" << msg << "]";
    }
  }
};

/**
 *  Statment handles are used to execute any queries against the
 * remote db.
 */
class OdbcStatmentHandle : public OdbcBaseHandle {
 public:
  OdbcStatmentHandle(OdbcDatabaseHandle& parent_environment_handle)
      : OdbcBaseHandle(SQL_HANDLE_STMT) {
    auto [status, msg] = validate_return_code(
        SQLAllocHandle(
            raw_handle_type_, parent_environment_handle.getRawHandle(), &raw_handle_),
        *this);
    if (!status) {
      LOG(ERROR) << msg;
      throw foreign_storage::ForeignStorageException(msg);
    }
  }
};

// struct to describe omnsci catalog column metadata.
// Instance stored in static structure to allow verification of
// remote db meta data.
struct OmniType {
  SQLTypes type;
  int dimensions;
  int scale;
  int size;
  std::string_view name;
  inline bool isEquivalent(const SQLTypeInfo& omnisci_typeinfo) {
    return omnisci_typeinfo.get_type() == type;
  }
};

std::map<SQLSMALLINT, OmniType> odbc_to_omnisci_typemap{
    {{SQL_BIGINT, {SQLTypes::kBIGINT, 0, 0, 8, "kBIGINT"sv}},
     {SQL_LONGVARCHAR, {SQLTypes::kTEXT, 0, 0, 4, "kTEXT"sv}},
     {SQL_INTEGER, {SQLTypes::kINT, 0, 0, 4, "kINT"sv}},
     {SQL_DOUBLE, {SQLTypes::kDOUBLE, 0, 0, 8, "kDOUBLE"sv}},
     {SQL_VARCHAR, {SQLTypes::kTEXT, 0, 0, 4, "kTEXT"sv}}}};

}  // namespace

namespace foreign_storage {

/*
 * OdbcConnectionImpl class.  Manages ODBC api calls.
 * The clase has an environment handle and db connection handlethat are
 * Statment handles are created as locals with methods.
 */

class OdbcConnectionImpl : public OdbcConnection {
 public:
  OdbcConnectionImpl(std::string dsn_name);
  size_t getRecordCnt(const std::string& sql_select);
  void validateRemoteMetaData(
      std::string sql_command,
      std::list<ColumnDescriptor const*>& catalog_sqltypes) override;
  ~OdbcConnectionImpl() {}

 private:
  // Struct passed to SQLDescribeCol to get column info,
  struct OdbcColumnDesc {
    std::string col_name = std::string(1024, '\0');
    SQLSMALLINT col_type = 0;
    SQLULEN data_size = 0;
    SQLSMALLINT decimal_digits = 0;
    SQLSMALLINT nullable = 0;
  };

  OdbcEnvironmentHandle environmentHandle_{};
  OdbcDatabaseHandle dbConnectionHandle_;
};

OdbcConnectionImpl::OdbcConnectionImpl(std::string dsn_name)
    : dbConnectionHandle_{environmentHandle_} {
  auto [status, msg] =
      validate_return_code(SQLConnect(dbConnectionHandle_.getRawHandle(),
                                      reinterpret_cast<SQLCHAR*>(&dsn_name[0]),
                                      dsn_name.length(),
                                      NULL,
                                      0,
                                      NULL,
                                      0),
                           dbConnectionHandle_);
  if (!status) {
    LOG(ERROR) << msg << " for [" + dsn_name + "]";
    throw ForeignStorageException(msg);
  }
}

size_t OdbcConnectionImpl::getRecordCnt(const std::string& sql_select) {
  std::string sql_counter = "select count(1) from (" + sql_select + ")";

  OdbcStatmentHandle query_statment_handle(dbConnectionHandle_);
  size_t num_rows = 0;

  auto [status, msg] =
      validate_return_code(SQLBindCol(query_statment_handle.getRawHandle(),
                                      1,
                                      SQL_C_LONG,
                                      &num_rows,
                                      sizeof(num_rows),
                                      0),
                           query_statment_handle);

  if (!status) {
    LOG(ERROR) << msg;
    throw ForeignStorageException("Error in getRecord SQLBindCol");
  }

  std::tie(status, msg) =
      validate_return_code(SQLExecDirect(query_statment_handle.getRawHandle(),
                                         reinterpret_cast<SQLCHAR*>(&sql_counter[0]),
                                         SQL_NTS),
                           query_statment_handle);

  if (!status) {
    LOG(ERROR) << msg;
    throw ForeignStorageException("Error in getRecord SQLExecDirect");
  }

  std::tie(status, msg) = validate_return_code(
      SQLFetch(query_statment_handle.getRawHandle()), query_statment_handle);

  if (!status) {
    LOG(ERROR) << msg;
    throw ForeignStorageException("Error in getRecord SQLFetch");
  }

  return num_rows;
}

void OdbcConnectionImpl::validateRemoteMetaData(
    std::string sql_command,
    std::list<ColumnDescriptor const*>& cat_columns) {
  OdbcStatmentHandle query_statment_handle(dbConnectionHandle_);

  auto [status, msg] =
      validate_return_code(SQLPrepare(query_statment_handle.getRawHandle(),
                                      reinterpret_cast<SQLCHAR*>(&sql_command[0]),
                                      sql_command.length()),
                           query_statment_handle);

  if (!status) {
    LOG(ERROR) << msg;
    throw ForeignStorageException("Error in validateRemoteData SQLPrepare");
  }

  SQLSMALLINT num_columns = 0;

  std::tie(status, msg) = validate_return_code(
      SQLNumResultCols(query_statment_handle.getRawHandle(), &num_columns),
      query_statment_handle);

  if (!status) {
    LOG(ERROR) << msg;
    throw ForeignStorageException("Error in validateRemoteData SQLNumResultsCols");
  }

  if (num_columns != boost::numeric_cast<double>(cat_columns.size())) {
    throw ForeignStorageException{"Error.  Number of columns" +
                                  std::to_string(num_columns) + "returned for query [" +
                                  sql_command +
                                  "] does not match OmniSci catalog column size of " +
                                  std::to_string(cat_columns.size())};
  }
  // Allocate a descriptor for every column in the table.
  std::vector<OdbcColumnDesc> descriptions(num_columns);
  for (auto desc : cat_columns | boost::adaptors::indexed(0)) {
    auto cd = descriptions[desc.index()];
    SQLSMALLINT actual_column_name_len = 0;

    std::tie(status, msg) =
        validate_return_code(SQLDescribeCol(query_statment_handle.getRawHandle(),
                                            desc.index() + 1,
                                            (SQLCHAR*)(&(cd.col_name)[0]),
                                            cd.col_name.length(),
                                            &actual_column_name_len,
                                            &(cd.col_type),
                                            &(cd.data_size),
                                            &(cd.decimal_digits),
                                            &(cd.nullable)),
                             query_statment_handle);

    if (!status) {
      LOG(ERROR) << msg;
      throw ForeignStorageException("Error in validateRemoteData SQLDescribeCol");
    }
    cd.col_name.resize(actual_column_name_len);

    auto omnisci_type = odbc_to_omnisci_typemap.find(cd.col_type);

    // TODO rather than throwing on the first error would be better to check all columns
    // accumulating errors and then throw (if any).
    if (omnisci_type == odbc_to_omnisci_typemap.end()) {
      throw ForeignStorageException("Type lookup failed for column " + cd.col_name +
                                    ". Col type = [" + std::to_string(cd.col_type) + "]");
    }

    const ColumnDescriptor* catalog_column_descriptor = desc.value();
    if (!omnisci_type->second.isEquivalent(catalog_column_descriptor->columnType)) {
      std::string lab = std::to_string(catalog_column_descriptor->columnType.get_type());
      throw ForeignStorageException{
          "For column " + cd.col_name +
          " catalog type and foreign db type don't match. Remote Db [" +
          std::to_string(cd.col_type) + "] Catalog type [" +
          std::to_string(catalog_column_descriptor->columnType.get_type()) + "]"};
    }
  }
  return;
}

std::unique_ptr<OdbcConnection> OdbcConnection::create(const std::string& name) {
  return std::make_unique<OdbcConnectionImpl>(name);
}
OdbcConnection::~OdbcConnection() {}
}  // namespace foreign_storage
