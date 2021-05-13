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

// Struct passed to SQLDescribeCol to get column info,
struct OdbcColumnDesc {
  // Depending on the type of column names are around 128 long
  // With scheme qualification they should still fit into 2048.
  // If the field is too small SQLDescribeCol should return
  // SQL_SUCCESS_WITH_INFO. providing the correct length in a
  // parameter.  TODO detect this situation and increase col_name.
  // NOTE postgres behaves this way, while sqlite does not.
  std::string col_name = std::string(2048, '\0');
  SQLSMALLINT col_type = 0;
  SQLULEN data_size = 0;
  SQLSMALLINT decimal_digits = 0;
  SQLSMALLINT nullable = 0;
};

/*
 * CHECK_STATUS and THROW_STATUS - Wrapping CHECK and throw in these
 * macros allows the  correct line number is reported in the logs
 */
#define CHECK_STATUS(odbc_status) \
  CHECK(std::get<0>(odbc_status)) << std::get<1>(odbc_status);

#define THROW_STATUS(odbc_status)                                               \
  {                                                                             \
    if (!std::get<0>(odbc_status)) {                                            \
      LOG(ERROR) << std::get<1>(odbc_status);                                   \
      throw foreign_storage::ForeignStorageException(std::get<1>(odbc_status)); \
    }                                                                           \
  }
#define VALIDATE_WITH_DETAIL(return_code, message, detail)     \
  {                                                            \
    if (!return_code) {                                        \
      message += " .Extra details [" + detail + "]";           \
      LOG(ERROR) << message;                                   \
      throw foreign_storage::ForeignStorageException(message); \
    }                                                          \
  }
/**
 *  Utility functions to process extract
 * diagnositc odbc information.
 */
std::string get_sql_details(SQLSMALLINT handle_type, SQLHANDLE raw_handle) {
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

/**
 ***   OdbcBaseHandle ***l
 */
class OdbcBaseHandle {
  /*
   * Base (abstract) class to manage the raw_handle for
   * all odbc handles.  An odbc raw handle will be required
   * in all ODBC api calls; the type of the handle depends
   * on the call
   */
 protected:
  OdbcBaseHandle(SQLSMALLINT handle_type, SQLPOINTER raw_parent_handle)
      : raw_handle_type_(handle_type) {
    THROW_STATUS(sqlCallValidation(
        SQLAllocHandle(raw_handle_type_, raw_parent_handle, &raw_handle_)));
  }

 public:
  SQLPOINTER getRawHandle() { return raw_handle_; }

  SQLSMALLINT getType() const { return raw_handle_type_; }

  virtual ~OdbcBaseHandle() = 0;

  OdbcStatus sqlCallValidation(RETCODE odbc_status) {
    // SQL_SUCCESS_WITH_INFO may be reporting a situation/error that is recoverable - for
    // example: Error SQLSTATE = [01004]. Native Error Code = [-2]. Details:"The buffer
    // was too small for the colName."
    // TODO change this interface to allow the calling code to recover in these situation;
    // for now treat SQL_SUCCESS_WITH_INFO as an error and report the messages.
    if (SQL_SUCCEEDED(odbc_status)) {
      if (odbc_status == SQL_SUCCESS_WITH_INFO) {
        // treat as error - see above
        return {false, get_sql_details(getType(), getRawHandle())};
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
    err_msg << get_sql_details(getType(), getRawHandle());
    return {false, err_msg.str()};
  }

 protected:
  SQLSMALLINT raw_handle_type_ = 0;
  SQLPOINTER raw_handle_ = nullptr;

 private:
  OdbcBaseHandle(const OdbcBaseHandle&) = delete;
  OdbcBaseHandle& operator=(const OdbcBaseHandle&) = delete;
};

OdbcBaseHandle::~OdbcBaseHandle() {
  auto [status, msg] = sqlCallValidation(SQLFreeHandle(raw_handle_type_, raw_handle_));
  CHECK(status) << "Error in ~OdbcBaseHandle allocation [" << msg << "]";
}

/*
 ***  OdbcEnvironmentHandle ***
 */

class OdbcEnvironmentHandle final : public OdbcBaseHandle {
  /*
   * The Environment handle is the first handle to be created and as
   * such doesn't have a 'parent' handle.
   *
   * It can be configured with a range of attributes
   * TODO - as different remote dbs are used the setting of the attibute(s)
   * via SQLSetEnvAttr may need to be configurable.
   */

  // Note regarding 'void* ValuePtr' argument for SQLSetEnvAttr.
  // From the Microsoft ODBC documantation for a windows implementation.
  //
  // ValuePtr - [Input] Pointer to the value to be associated with Attribute.
  // Depending on the value of Attribute, ValuePtr will be a 32-bit integer
  // value or point to a null-terminated character string
  //
  // Leaving aside the different sizes of int and longs on different operating systems
  // From the iODBC headers SQLPOINTER is a typedef for void* and SQL_OV_ODBC3 is
  // the unsigned long constant 3UL.  In this case the function expects
  // ValuePtr to be  void* ptr that contains the intergral vale 3UL.
  //

 public:
  OdbcEnvironmentHandle() : OdbcBaseHandle(SQL_HANDLE_ENV, nullptr) {
    SQLAllocHandle(raw_handle_type_, nullptr, &raw_handle_);
    auto [status, msg] =
        sqlCallValidation(SQLAllocHandle(raw_handle_type_, nullptr, &raw_handle_));
    if (!status) {
      LOG(ERROR) << msg;
      throw foreign_storage::ForeignStorageException(
          "Error in OdbcEnvironmentHandle allocation");
    }

    THROW_STATUS(
        sqlCallValidation(SQLSetEnvAttr(getRawHandle(),
                                        SQL_ATTR_ODBC_VERSION,
                                        reinterpret_cast<SQLPOINTER>(SQL_OV_ODBC3),
                                        SQL_IS_UINTEGER)));
  }
};

/*
 ***  OdbcDatabaseHandle ***
 */

class OdbcDatabaseHandle final : public OdbcBaseHandle {
  /*
   * Usually the second handle created (taking an environment handle as its parent).
   * The Database handle is used to manage the connection to the remote db.  It is
   * used as the parent for subsquent handles that perform actions on the db.
   */
 public:
  OdbcDatabaseHandle(OdbcEnvironmentHandle& parent_environment_handle)
      : OdbcBaseHandle(SQL_HANDLE_DBC, parent_environment_handle.getRawHandle()) {}
  ~OdbcDatabaseHandle() {
    auto [status, msg] = sqlCallValidation(SQLDisconnect(raw_handle_));
    if (!status) {
      LOG(ERROR) << "Error in ~OdbcDatabaseHandle allocation [" << msg << "]";
    }
  }
  std::string getDBMSType() {
    static constexpr int32_t dbms_name_max_size = 1024;
    std::string dbms_name(dbms_name_max_size, '\0');
    SQLSMALLINT actual_buffer_size;
    // If the 1024 wasn't big enough SQLGetInfo will return success with info
    // with the actual length returned in actual_buffer_size.
    // As with the other places this happens the check/validation code treats this
    // as an error.  TODO check for this condition and reallocate the buffer.
    CHECK_STATUS(sqlCallValidation(SQLGetInfo(raw_handle_,
                                              SQL_DBMS_NAME,
                                              &dbms_name[0],
                                              dbms_name.length(),
                                              &actual_buffer_size)));

    dbms_name.resize(actual_buffer_size);
    return dbms_name;
  }
};

/*
 ***  template an function map for binding block of memory to columns  ***
 */

template <class T, SQLSMALLINT i>
RETCODE data_binder(int8_t* datablock, SQLPOINTER handle, SQLSMALLINT column_index) {
  return SQLBindCol(handle, column_index, i, datablock, sizeof(T), 0);
}

static const std::map<SQLTypes, std::function<RETCODE(int8_t*, SQLPOINTER, SQLSMALLINT)>>
    data_binding_function_map = {
        {SQLTypes::kDATE, &data_binder<SQL_DATE_STRUCT, SQL_TYPE_DATE>},
        {SQLTypes::kINT, &data_binder<SQLINTEGER, SQL_INTEGER>},
        {SQLTypes::kSMALLINT, &data_binder<SQLSMALLINT, SQL_SMALLINT>},
        {SQLTypes::kTINYINT, &data_binder<SQLCHAR, SQL_TINYINT>},
        {SQLTypes::kBIGINT, &data_binder<SQLBIGINT, SQL_C_SBIGINT>},
        {SQLTypes::kDOUBLE, &data_binder<SQLDOUBLE, SQL_DOUBLE>},
        {SQLTypes::kFLOAT, data_binder<SQLREAL, SQL_REAL>}};

/*
 ***  OdbcSelectHandle ***
 */

class OdbcSelectHandle : public OdbcBaseHandle {
  /*
   * An abstract class that manages all 'actions' on the remote db, such as preparing and
   * executing sql statements.
   *
   * Inherited by OdbcMultipleRecordSelectHandle and  OdbcSingleRecordSelectHandle
   */

 public:
  OdbcSelectHandle(OdbcDatabaseHandle& parent_environment_handle)
      : OdbcBaseHandle(SQL_HANDLE_STMT, parent_environment_handle.getRawHandle()) {}

  void bindColumnData(SQLTypes omnisci_column_type,
                      int8_t* datablock,
                      SQLSMALLINT column_index) {
    auto function_itr = data_binding_function_map.find(omnisci_column_type);
    CHECK(function_itr != data_binding_function_map.end());
    CHECK_STATUS(
        sqlCallValidation(function_itr->second(datablock, getRawHandle(), column_index)));
  }

  void bindTxtColumn(int8_t* datablock, size_t row_size, SQLSMALLINT column_index) {
    CHECK_STATUS(sqlCallValidation(
        SQLBindCol(raw_handle_, column_index, SQL_C_CHAR, datablock, row_size, 0)));
  }

  void prepare(const std::string& sql_command) {
    auto [return_code, message] = sqlCallValidation(
        SQLPrepare(getRawHandle(),
                   reinterpret_cast<SQLCHAR*>(const_cast<char*>(&sql_command[0])),
                   sql_command.length()));
    VALIDATE_WITH_DETAIL(return_code, message, sql_command);
  }

  void execDirectSql(const std::string& sql_command) {
    auto [return_code, message] = sqlCallValidation(
        SQLExecDirect(getRawHandle(),
                      reinterpret_cast<SQLCHAR*>(const_cast<char*>(&sql_command[0])),
                      SQL_NTS));
    VALIDATE_WITH_DETAIL(return_code, message, sql_command);
  }
  OdbcColumnDesc describeCol(SQLSMALLINT column_index) {
    OdbcColumnDesc cd;
    SQLSMALLINT actual_column_name_len = 0;
    CHECK_STATUS(sqlCallValidation(
        SQLDescribeCol(getRawHandle(),
                       column_index,  // Note Odbc columns start numbering from 1
                       reinterpret_cast<SQLCHAR*>(&(cd.col_name)[0]),
                       cd.col_name.length(),
                       &actual_column_name_len,
                       &(cd.col_type),
                       &(cd.data_size),
                       &(cd.decimal_digits),
                       &(cd.nullable))));

    cd.col_name.resize(actual_column_name_len);
    return cd;
  }
  std::string columnType(SQLSMALLINT column_index) {
    // As long as SQL_SUCCESS_WITH_INFO is treated as an error,
    // if column type is too big for 1024 SQLColAttribute will error
    SQLSMALLINT column_type_length{1024};
    std::string column_type(column_type_length, ' ');

    THROW_STATUS(
        sqlCallValidation(SQLColAttribute(getRawHandle(),
                                          column_index,
                                          SQL_COLUMN_TYPE_NAME,
                                          reinterpret_cast<SQLCHAR*>(&column_type[0]),
                                          column_type.length(),
                                          &column_type_length,
                                          nullptr)));

    column_type.resize(column_type_length);
    return column_type;
  }

  virtual ~OdbcSelectHandle() = 0;

  // TODO add a set of phases to ensure calls are made in the appropriate order as in -
  // OdbcSelectPhase getPhase() { return phase_; }
};

OdbcSelectHandle::~OdbcSelectHandle() {}

/*
 ***  OdbcMultipleRecordSelectHandle ***
 */

class OdbcMultipleRecordSelectHandle final : public OdbcSelectHandle {
  /*
   * Uses its constructor to set options to read allow multiple rows
   * to be read in a single efficient amd provides methods to return
   * blocks of records.
   */
 public:
  OdbcMultipleRecordSelectHandle(OdbcDatabaseHandle& parent_environment_handle,
                                 int64_t num_rows_to_select)
      : OdbcSelectHandle(parent_environment_handle)
      , numRowsRequested_(num_rows_to_select) {
    CHECK_STATUS(sqlCallValidation(SQLSetStmtAttr(
        getRawHandle(), SQL_ATTR_PARAM_BIND_TYPE, SQL_PARAM_BIND_BY_COLUMN, 0)));
    // Note set the number of rows to fetch to numRowsRequested_
    CHECK_STATUS(
        sqlCallValidation(SQLSetStmtAttr(getRawHandle(),
                                         SQL_ATTR_ROW_ARRAY_SIZE,
                                         reinterpret_cast<SQLPOINTER>(numRowsRequested_),
                                         0)));
    // Note differes from call above.  Sets the location for the ODBC layer to set
    // the number of rows that were fetched.
    CHECK_STATUS(sqlCallValidation(SQLSetStmtAttr(
        getRawHandle(), SQL_ATTR_ROWS_FETCHED_PTR, (SQLPOINTER)&numRowsFetched_, 0)));
  }

  SQLUINTEGER getNumRowsFetched() { return (numRowsFetched_); }

  void setStmtAttrRowStatusPtr(int64_t num_rows_to_select) {
    rowValidationReturnCode_.resize(num_rows_to_select);
    CHECK_STATUS(sqlCallValidation(
        SQLSetStmtAttr(getRawHandle(),
                       SQL_ATTR_ROW_STATUS_PTR,
                       reinterpret_cast<SQLPOINTER>(&rowValidationReturnCode_[0]),
                       0)));
  }

  void fetchRecordNextBlock() {
    // The number of records in the block has been pre-calculated It should be the the
    // same size as the number of records expected by the chunk being filled.  We should
    // always get the exact number of record back; SQL_NO_DATA is therefore considered an
    // error.
    THROW_STATUS(sqlCallValidation(SQLFetchScroll(getRawHandle(), SQL_FETCH_NEXT, 0)));
  }

  void validateIndividualRowReturnCodes() {
    if (rowValidationReturnCode_.size() == 0) {
      return;
    }
    auto itr = std::find_if(rowValidationReturnCode_.begin(),
                            rowValidationReturnCode_.end(),
                            [](auto return_code) { return !SQL_SUCCEEDED(return_code); });
    CHECK(itr == rowValidationReturnCode_.end())
        << "Invalid row at index [" << (itr - rowValidationReturnCode_.begin())
        << "] returned.";
  }

 private:
  std::vector<SQLUSMALLINT> rowValidationReturnCode_;
  SQLUINTEGER numRowsFetched_{0};
  int64_t numRowsRequested_;
};

/*
 ***  OdbcSingleRecordSelectHandle ***
 */

class OdbcSingleRecordSelectHandle final : public OdbcSelectHandle {
 public:
  OdbcSingleRecordSelectHandle(OdbcDatabaseHandle& parent_environment_handle)
      : OdbcSelectHandle(parent_environment_handle) {}

  void fetchRecord() { THROW_STATUS(sqlCallValidation(SQLFetch(getRawHandle()))); }
};

/*
 * End of Odbc handle classes.
 */

static std::map<SQLSMALLINT, foreign_storage::RemoteColumnDescription>
    odbc_to_omnisci_reference_map__{
        {{SQL_LONGVARCHAR, {SQLTypes::kTEXT, 0, 4, "kTEXT"sv, ""}},
         {SQL_VARCHAR, {SQLTypes::kTEXT, 0, 4, "kTEXT"sv, ""}},
         //{SQL_TYPE_DATE, {SQLTypes::kDATE, 0, 4, "kDATE"sv}},
         {SQL_BIGINT, {SQLTypes::kBIGINT, 0, 8, "kBIGINT"sv, ""}},
         {SQL_SMALLINT, {SQLTypes::kSMALLINT, 0, 2, "kSMALLINT"sv, ""}},
         {SQL_INTEGER, {SQLTypes::kINT, 0, 4, "kINT"sv, ""}},
         {SQL_TINYINT, {SQLTypes::kTINYINT, 0, 4, "kTINYINT"sv, ""}},
         {SQL_DOUBLE, {SQLTypes::kDOUBLE, 0, 8, "kDOUBLE"sv, ""}},
         {SQL_FLOAT, {SQLTypes::kFLOAT, 0, 4, "kFLOAT"sv, ""}}}};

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
  size_t getRecordCnt(const std::string& sql_select) override;

  void getRemoteColumnDetailsValidateRemoteMetaData(
      std::string sql_command,
      std::list<ColumnDescriptor const*>& catalog_sqltypes,
      std::vector<foreign_storage::RemoteColumnDescription>& remote_column_details)
      override;

  void runSelectCmd(int64_t table_row_offset,
                    uint32_t num_rows_to_select,
                    std::string select_command,
                    SQLTypes omnsci_column_type,
                    std::string remote_column_name,
                    int8_t* results) override;

  ~OdbcConnectionImpl() {}

 private:
  OdbcEnvironmentHandle environmentHandle_{};
  OdbcDatabaseHandle dbConnectionHandle_;
  std::string dbmsTypeName_{};  // will be set to something like SQLite, PostgreSQL
};

OdbcConnectionImpl::OdbcConnectionImpl(std::string dsn_name)
    : dbConnectionHandle_{environmentHandle_} {
  THROW_STATUS(dbConnectionHandle_.sqlCallValidation(
      SQLConnect(dbConnectionHandle_.getRawHandle(),
                 reinterpret_cast<SQLCHAR*>(&dsn_name[0]),
                 dsn_name.length(),
                 NULL,
                 0,
                 NULL,
                 0)));
  dbmsTypeName_ = dbConnectionHandle_.getDBMSType();
}

size_t OdbcConnectionImpl::getRecordCnt(const std::string& sql_select) {
  // Note postgres requires the 'as name' for the subquery.
  std::string sql_counter = "select count(1) from (" + sql_select + ") as alias_name";

  OdbcSingleRecordSelectHandle query_statement_handle(dbConnectionHandle_);
  size_t num_rows = 0;
  query_statement_handle.bindColumnData(SQLTypes::kINT, (int8_t*)&num_rows, 1);
  query_statement_handle.execDirectSql(sql_counter);

  query_statement_handle.fetchRecord();

  return num_rows;
}

void OdbcConnectionImpl::getRemoteColumnDetailsValidateRemoteMetaData(
    std::string sql_command,
    std::list<ColumnDescriptor const*>& cat_columns,
    std::vector<foreign_storage::RemoteColumnDescription>& remote_column_details) {
  OdbcSingleRecordSelectHandle query_statement_handle(dbConnectionHandle_);

  query_statement_handle.prepare(sql_command);
  SQLSMALLINT num_columns = 0;

  THROW_STATUS(query_statement_handle.sqlCallValidation(
      SQLNumResultCols(query_statement_handle.getRawHandle(), &num_columns)));

  if (num_columns != boost::numeric_cast<SQLSMALLINT>(cat_columns.size())) {
    throw ForeignStorageException{"Error.  Number of columns [" +
                                  std::to_string(num_columns) +
                                  "] returned for remote db query [" + sql_command +
                                  "] does not match OmniSci catalog column size of " +
                                  std::to_string(cat_columns.size())};
  }

  for (auto desc : cat_columns | boost::adaptors::indexed(0)) {
    auto cd = query_statement_handle.describeCol(desc.index() + 1);

    auto omnisci_ref_type = odbc_to_omnisci_reference_map__.find(cd.col_type);

    // TODO rather than throwing on the first error would be better to check all columns
    // accumulating errors and then throw (if any).
    if (omnisci_ref_type == odbc_to_omnisci_reference_map__.end()) {
      throw ForeignStorageException("Remote database type for column " + cd.col_name +
                                    " not currently supported by ODBC foreign storage "
                                    "interface. Remote column type = [" +
                                    std::to_string(cd.col_type) + "]");
    }
    const ColumnDescriptor* catalog_column_descriptor = desc.value();
    if (!omnisci_ref_type->second.isEquivalent(catalog_column_descriptor->columnType)) {
      auto remote_db_column_type = query_statement_handle.columnType(desc.index() + 1);
      throw ForeignStorageException{
          "Error. Remote db column [" + cd.col_name + "], type [" +
          remote_db_column_type + "] , type code [" + std::to_string(cd.col_type) + "] " +
          "does not map to omnisci column [" + catalog_column_descriptor->columnName +
          "], type [" + catalog_column_descriptor->columnType.get_type_name() + "]" +
          ", omnisci type code [" +
          std::to_string(catalog_column_descriptor->columnType.get_type()) + "]"};
    }
    foreign_storage::RemoteColumnDescription column_description =
        omnisci_ref_type->second;
    column_description.column_name = cd.col_name;
    column_description.data_size = cd.data_size;
    // TODO the decimal_digits / scale field will be used
    // for processing temporal and decimal values and isn't used yet.
    column_description.decimal_digits = cd.decimal_digits;
    remote_column_details.emplace_back(column_description);
  }
  return;
}

void OdbcConnectionImpl::runSelectCmd(int64_t table_row_offset,
                                      uint32_t num_rows_to_select,
                                      std::string select_command,
                                      SQLTypes omnisci_column_type,
                                      std::string remote_column_name,
                                      int8_t* results) {
  OdbcMultipleRecordSelectHandle query_statement_handle(dbConnectionHandle_,
                                                        num_rows_to_select);
  // We need to be able to make multiple selects (for multiple chunks) and assume we'll
  // get back consistent record sets as in records 0 - 32k, 32k to 64k etc, which is why
  // the limit statements are added.  However, for this to work the base sql command must
  // have an order by on a unique set of fields in the records returned.
  std::string augmented_select_cmd = "select " + remote_column_name + " from (" +
                                     select_command + ") as alias_name limit " +
                                     std::to_string(num_rows_to_select) + " offset " +
                                     std::to_string(table_row_offset) + ";";

  // Because select field from (select ...) nature of the command we will only ever select
  // column index 1.
  if (omnisci_column_type == SQLTypes::kTEXT) {
    query_statement_handle.prepare(augmented_select_cmd);
    auto col_descriptor = query_statement_handle.describeCol(1);
    query_statement_handle.bindTxtColumn(results, col_descriptor.data_size, 1);
  } else {
    query_statement_handle.bindColumnData(omnisci_column_type, results, 1);
  }

  query_statement_handle.execDirectSql(augmented_select_cmd);

  while (true) {
    query_statement_handle.fetchRecordNextBlock();

    SQLUSMALLINT num_rows_fetched = query_statement_handle.getNumRowsFetched();
    if (num_rows_fetched == num_rows_to_select) {
      query_statement_handle.validateIndividualRowReturnCodes();
      break;
    } else if (num_rows_fetched < num_rows_to_select) {
      // TODO copy data buffer and repeat.
      LOG(FATAL) << "Subset read not implemented yet. Number of records returned "
                    "returned from remote db [" +
                        std::to_string(num_rows_fetched) + "] . Expected [" +
                        std::to_string(num_rows_to_select) + "]";
    } else {
      LOG(FATAL) << "Inconsistend number of rows [" + std::to_string(num_rows_fetched) +
                        "] returned from remote db. Expected [" +
                        std::to_string(num_rows_to_select) + "]";
    }
  }
}
/*
 *  Static entry point.
 */
std::unique_ptr<OdbcConnection> OdbcConnection::create(const std::string& name) {
  return std::make_unique<OdbcConnectionImpl>(name);
}
OdbcConnection::~OdbcConnection() {}
}  // namespace foreign_storage
