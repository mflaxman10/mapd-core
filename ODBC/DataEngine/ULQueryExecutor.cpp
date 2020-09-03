// =================================================================================================
///  @file ULQueryExecutor.cpp
///
///  Implementation of the Class ULQueryExecutor
///
///  Copyright (C) 2005-2013 Simba Technologies Incorporated.
// =================================================================================================

#include "PersistentClient.h"
#include "sstream"

#include "BadColumnException.h"
#include "BadDefaultParamException.h"
#include "DSIResults.h"
#include "DSISimpleResultSet.h"
#include "DSISimpleRowCountResult.h"
#include "IColumn.h"
#include "ILogger.h"
#include "IParameterManager.h"
#include "IParameterSet.h"
#include "IParameterSetIter.h"
#include "IParameterSetStatusSet.h"
#include "IParameterSource.h"
#include "SqlData.h"
#include "ULConnection.h"
#include "ULQueryExecutor.h"
#include "ULResultSet.h"
#include "utilities/sql_pattern_changes.h"
#include "utilities/utilities.h"

#ifndef _WIN32
#include <termios.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#else
#include "boost/date_time/posix_time/posix_time.hpp"
#endif
#include <boost/algorithm/string.hpp>
#include <boost/core/ignore_unused.hpp>
#include <boost/lexical_cast.hpp>
#include <regex>
using namespace Simba::UltraLight;
using namespace Simba::DSI;
using namespace std;
using namespace boost;

void ULQueryExecutor::remove_schema_placeholder(std::string& tgt,
                                                const std::string& src) {
  size_t src_length = src.length();
  tgt.assign(src_length, ' ');
  bool have_dot = false;
  bool in_quote = false;
  unsigned int tgt_index = 0;
  for (unsigned int src_index = 0; src_index < src_length; ++src_index) {
    if (have_dot && src[src_index] != '.')
      have_dot = false;

    if (src[src_index] == '\'')
      in_quote = !in_quote;
    if (in_quote || !in_quote && !have_dot) {
      tgt[tgt_index++] = src[src_index];
    }
    if (!in_quote && src[src_index] == '.')
      have_dot = true;
  }
  tgt.erase(tgt_index);
}

simba_uint16 ULQueryExecutor::test_parameterized_number() const {
  static const std::regex qEx("([^'.*]\\?[^.*']|\\?$)");
  static const std::regex qEx1("(\\( *\\?)");
  static const std::regex qEx2("(\\? *,)");
  static const std::regex qEx3("(\\? *\\))");
  string qry = m_query;
  simba_uint16 param_count = 0;
  if (m_isParameterized) {
    std::smatch m;
    while (true) {
      if (!std::regex_search(qry, m, qEx)) {
        break;
      }
      param_count++;
      if (std::regex_search(qry, m, qEx1)) {
        qry = std::regex_replace(qry, qEx1, "X", std::regex_constants::format_first_only);
        continue;
      } else if (std::regex_search(qry, m, qEx2)) {
        qry = std::regex_replace(qry, qEx2, "X", std::regex_constants::format_first_only);
        continue;
      } else if (std::regex_search(qry, m, qEx3)) {
        qry = std::regex_replace(qry, qEx3, "X", std::regex_constants::format_first_only);
        continue;
      } else {
        ULTHROW(DIAG_WRONG_NUM_PARAMS, L"MDParseParams");
      }
    }
  }
  return param_count;
}

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////

ULQueryExecutor::ULQueryExecutor(ILogger* in_log,
                                 ULQueryExecutor::CMD_TYPE cmd_type,
                                 bool in_isParameterized,
                                 ULConnection* conn,
                                 std::string query)
    : m_log(in_log)
    , m_isParameterized(in_isParameterized)
    , m_paramCount(0)
    , m_isPrepared(false)
    , m_query(query)
    , command_type_(cmd_type)
    , insert_table_name_("")
    , insert_fields_(0)
    , m_pushedParams()
    , m_results(new DSIResults())
    , conn_(conn) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", __FILE__, std::to_string(__LINE__).c_str());

  // sets m_paramCount
  m_paramCount = test_parameterized_number();

  // Create the results. This is necessary even though no execution has happened as ODBC
  // allows metadata to be returned at prepare time. If your data source cannot return
  // metadata before execution, simply create an empty result set with no columns at
  // prepare time, and then create the proper columns at execution time. Note that some
  // applications may have problems with the lack of metadata, however ODBC states that
  // applications should not rely on metadata at prepare. You should test to determine if
  // any key applications have problems if you cannot return metadata until execution.
  TRowSet row_set;
  if (is_insert(command_type_)) {
    m_results->AddResult(new DSISimpleRowCountResult((simba_unsigned_native)1));
  } else {
    if (is_select(command_type_)) {
      set_select_meta_data(row_set);
    }
    m_results->AddResult(new ULResultSet(m_log, row_set));
  }
}

void ULQueryExecutor::add_insert_fields(std::vector<std::string>& fields) {
  insert_fields_ = fields;
}

void ULQueryExecutor::reorder_field_vector(TRowDescriptor& row_descriptor) {
  std::map<std::string, TColumnType> sort_map;
  for (auto ele : row_descriptor) {
    boost::algorithm::to_lower(ele.col_name);
    sort_map.emplace(ele.col_name, ele);
  }
  row_descriptor.clear();
  for (auto index : insert_fields_) {
    auto descriptor_ref = sort_map.find(index);
    if (descriptor_ref == sort_map.end()) {
      std::vector<simba_wstring> err_details{
          L"Column [" + simba_wstring(index) + L"] not found in table [" +
          simba_wstring(insert_table_name_) + L"] for insert sql " +
          simba_wstring(m_query)};

      throw BadColumnException(
          L"InvalidColumnName", err_details, NO_ROW_NUMBER, COLUMN_NUMBER_UNKNOWN);
    }
    row_descriptor.push_back(descriptor_ref->second);
  }
}
////////////////////////////////////////////////////////////////////////////////////////////////////
ULQueryExecutor::~ULQueryExecutor() {
  ;  // Do nothing.
}
void ULQueryExecutor::add_insert_table_name(const std::string& table_name) {
  insert_table_name_ = table_name;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::CancelExecute() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "CancelExecute");

  // It's not possible to cancel execution in the UltraLight driver, as there is no actual
  // 'execution', everything is already hardcoded within the driver. Note that if you do
  // implement cancellation, the canceled thread (the one doing the work, not the one that
  // enters this function) should throw an OperationCanceledException to properly indicate
  // that the operation was canceled.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::ClearCancel() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "ClearCancel");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::PopulateParameters(IParameterManager* in_parameterManager) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "PopulateParameters");

  IParameterSource* paramSource;
  TTableDetails table_details;

  // PopulateParameters is called only when the statement is prepared via
  // SQLPrepare().
  m_isPrepared = true;

  if (!is_insert(command_type_)) {
    ULTHROW(DIAG_INVALID_INFO_TYPE, L"MDParamInsert");
  }

  if (m_isParameterized) {
    conn_->m_client->get_table_details(table_details, insert_table_name_);
    // Note as of May 2020 if the command is_Parameterized it must
    // be an insert command; however going forward this may not be the case.
    if (is_insert(command_type_)) {
      if (insert_fields_.size() > 0) {
        reorder_field_vector(table_details.row_desc);
      }
    }

    simba_uint16 i = 0;
    for (const auto& col : table_details.row_desc) {
      SQLTypeDefinition sD = getTypeDefinition(col.col_type.type);

      paramSource = in_parameterManager->RegisterParameter(++i);
      paramSource->SetParameterType(DSI_PARAM_INPUT);
      paramSource->SetSQLType(sD.dataType);
      // Deal with specific case
      switch (col.col_type.type) {
        case TDatumType::STR: {
          paramSource->SetLength(col.col_type.precision);
          break;
        }
        case TDatumType::DECIMAL: {
          paramSource->SetLength((simba_int16)col.col_type.precision);
          paramSource->SetScale((simba_int16)col.col_type.scale);
          break;
        }
        case TDatumType::LINESTRING:
        case TDatumType::POLYGON:
        case TDatumType::MULTIPOLYGON: {
          std::vector<simba_wstring> err;
          err.push_back("Geometry parameter types not allowed in prepare statement");
          throw BadDefaultParamException(L"AttrDataTypeNotRecog", err);
        }
        default:
          break;
      }
    }
  }
}
///////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::PushParamData(simba_unsigned_native in_paramSet,
                                    IParameterSource* in_paramSrc) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "PushParamData");

  if (in_paramSrc->IsInputDefaultValue()) {
    // Don't allow default values for parameters in this example. Your data source may
    // allow default values for things like stored procedures.
    throw BadDefaultParamException(
        L"DefaultParamNotAllowed", in_paramSet, in_paramSrc->GetParameterNumber());
  }
  simba_uint32 outLen;
  SqlData* sqldata = in_paramSrc->GetInputSqlData();
  simba_int16 sqltype = sqldata->GetMetadata()->GetSqlType();
  MAPD_PUSHED_PARAM pParam;
  ostringstream convert;

  if (sqldata->IsNull()) {
    pParam.value = std::shared_ptr<std::string>(new std::string("NULL"));
    pParam.stringValue = "'";
    m_pushedParams.push(pParam);
    return;
  }
  convert.clear();
  convert.str("");

  switch (sqltype) {
    case SQL_VARCHAR:
    case SQL_CHAR: {
      const simba_char* cStr =
          reinterpret_cast<const simba_char*>(in_paramSrc->GetInputData(outLen));
      pParam.value = std::shared_ptr<std::string>(new std::string(cStr, cStr + outLen));
      pParam.stringValue = "'";
      m_pushedParams.push(pParam);
      break;
    }
    case SQL_BIT: {
      if (sqldata->GetMetadata()->IsUnsigned()) {
        const simba_uint8* simbaInt =
            reinterpret_cast<const simba_uint8*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      } else {
        const simba_int8* simbaInt =
            reinterpret_cast<const simba_int8*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      }
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_SMALLINT: {
      if (sqldata->GetMetadata()->IsUnsigned()) {
        const simba_uint16* simbaInt =
            reinterpret_cast<const simba_uint16*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      } else {
        const simba_uint16* simbaInt =
            reinterpret_cast<const simba_uint16*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      }
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_INTEGER: {
      if (sqldata->GetMetadata()->IsUnsigned()) {
        const simba_uint32* simbaInt =
            reinterpret_cast<const simba_uint32*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      } else {
        const simba_uint32* simbaInt =
            reinterpret_cast<const simba_uint32*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      }
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_BIGINT: {
      if (sqldata->GetMetadata()->IsUnsigned()) {
        const simba_uint64* simbaInt =
            reinterpret_cast<const simba_uint64*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      } else {
        const simba_uint64* simbaInt =
            reinterpret_cast<const simba_uint64*>(in_paramSrc->GetInputData(outLen));
        convert << *simbaInt;
      }
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_REAL: {
      const simba_double32* sFloat =
          reinterpret_cast<const simba_double32*>(in_paramSrc->GetInputData(outLen));
      convert << *sFloat;
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_FLOAT:
    case SQL_DOUBLE: {
      const simba_double64* sDouble =
          reinterpret_cast<const simba_double64*>(in_paramSrc->GetInputData(outLen));
      convert << *sDouble;
      pParam.value = std::shared_ptr<std::string>(new std::string(convert.str()));
      pParam.stringValue = "";
      break;
    }
    case SQL_DECIMAL:
    case SQL_NUMERIC: {
      const TDWExactNumericType* tdwNumeric =
          reinterpret_cast<const TDWExactNumericType*>(in_paramSrc->GetInputData(outLen));
      pParam.value =
          std::shared_ptr<std::string>(new std::string(tdwNumeric->ToString()));
      pParam.stringValue = "'";
      break;
    }
    case SQL_DATE: {
      const TDWDate* dt =
          reinterpret_cast<const TDWDate*>(in_paramSrc->GetInputData(outLen));
      pParam.value = std::shared_ptr<std::string>(new std::string(dt->ToString()));
      pParam.stringValue = "'";
      break;
    }
    case SQL_TIME: {
      const TDWTime* tm =
          reinterpret_cast<const TDWTime*>(in_paramSrc->GetInputData(outLen));
      pParam.value = std::shared_ptr<std::string>(new std::string(tm->ToString()));
      pParam.stringValue = "'";
      break;
    }
    case SQL_TIMESTAMP: {
      const TDWTimestamp* ts =
          reinterpret_cast<const TDWTimestamp*>(in_paramSrc->GetInputData(outLen));
      pParam.value = std::shared_ptr<std::string>(new std::string(ts->ToString()));
      pParam.stringValue = "'";
      break;
    }
  }
  m_pushedParams.push(pParam);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::FinalizePushedParamData() {
  ENTRANCE_LOG(
      m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "FinalizePushedParamData");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULQueryExecutor::IsBulkExecuteSupported(
    simba_unsigned_native /*in_numberParameterSets*/,
    const std::vector<IBulkParameterProcessor*>& /*in_processors*/) {
  return false;
}

void quote_escape(const std::string& source, std::string& target) {
  // clear target first or we might append to previous field
  target.clear();
  // adds an 'escape' single quote for odd numbers of quotes in source.
  unsigned int quote_counter = 0;
  // reserver a bit of extra space - unlikely to have many quotes
  // in string.
  target.reserve(source.length() + 2);
  for (auto c : source) {
    if (c == '\'') {
      quote_counter++;
    } else {
      if (quote_counter != 0) {
        // if quote_counter is odd increment by one to add a quote
        quote_counter += (quote_counter & 0x1);
        while (quote_counter) {
          target += '\'';
          quote_counter--;
        }
      }
      target += c;
    }
  }
}
////////////////////////////////////////////////////////////////////////////////////////////////////

bool process_for_power_bi_date_case(std::string& query) {
  // At the moment we are unable to process two sides of a case that
  // with different types.  Once we can this function should be removed.
  static const std::regex else_part("else\\s+?\\{\\s*?ts\\s+?'1899-12-28 00:00:00'\\}");
  static const std::regex case_catcher(
      "case when.*is not null then cast.*else.*ts.*\'1899-12-28 00:00:00");
  std::smatch matches;
  bool found = std::regex_search(query, matches, case_catcher);
  if (found) {
    query = std::regex_replace(query, else_part, " ");
  }
  return found;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void ULQueryExecutor::Execute(IWarningListener* in_warningListener,
                              IParameterSetIter* in_inputParamSetIter,
                              IParameterSetIter* in_outputParamSetIter,
                              IParameterSetStatusSet* in_paramSetStatusSet) {
  boost::ignore_unused(in_warningListener);
  boost::ignore_unused(in_outputParamSetIter);
  typedef struct {
    string odbcEx;
    string sql;
  } TC;
  TC tc[] = {
      ", *SQL_BIT",     " AS INTEGER",        ", *SQL_SMALLINT",  " AS SMALLINT",
      ", *SQL_INTEGER", " AS INTEGER",        ", *SQL_BIGINT",    " AS BIGINT",
      ", *SQL_NUMERIC", " AS DECIMAL",        ", *SQL_DECIMAL",   " AS DECIMAL",
      ", *SQL_FLOAT",   " AS FLOAT",          ", *SQL_REAL",      " AS REAL",
      ", *SQL_DOUBLE",  " AS DOUBLE",         ", *SQL_CHAR",      " AS VARCHAR(32767)",
      ", *SQL_VARCHAR", " AS VARCHAR(32767)", ", *SQL_TIMESTAMP", " AS TIMESTAMP",
      ", *SQL_DATE",    " AS DATE",           ", *SQL_TIME",      " AS TIME"};
  size_t tc_size = sizeof(tc) / sizeof(tc[0]);
  TC ec[] = {"fn +YEAR *\\(",        "extract (year from ",
             "fn +MONTH *\\(",       "extract (month from ",
             "fn +DAY *\\(",         "extract (day from ",
             "fn +DAYOFMONTH *\\(",  "extract (day from ",
             "fn +HOUR *\\(",        "extract (hour from ",
             "fn +MINUTE *\\(",      "extract (minute from ",
             "fn +SECOND *\\(",      "extract (second from ",
             "fn +QUARTER *\\(",     "extract (quarter from ",
             "fn +DOW *\\(*",        "extract (dow from ",
             "fn +DAYOFWEEK *\\(*",  "extract (dow from ",
             "fn +ISODOW *\\(*",     "extract (isdow from ",
             "fn +DOY *\\(*",        "extract (doy from ",
             "fn +DAYOFYEAR *\\(*",  "extract (doy from ",
             "fn +QUARTERDAY *\\(*", "extract (quarterday from ",
             "fn +EPOCH *\\(*",      "extract (epoch from ",
             "fn +WEEK *\\(*",       "extract (week from "};
  size_t ec_size = sizeof(ec) / sizeof(ec[0]);
  std::regex dayNameEx("(\\{ *fn +DAYNAME *\\((.+?) *\\))");

  std::regex qEx("([^'.*]\\?[^.*'])");
  std::regex qEx1("(\\( *\\?)");
  std::regex qEx2("(\\? *,)");
  std::regex qEx3("(\\? *\\))");

  std::smatch m;

  std::regex dateTruncYearEx(
      "( *\\( *\\{fn CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{fn CONVERT *\\( "
      "*\\{fn TRUNCATE *\\( *\\(-1 *\\* "
      "* *\\( *\\{fn DAYOFYEAR *\\((.+?) *\\) *\\} - 1 *\\) *\\),0 *\\) *\\}, SQL_BIGINT "
      "*\\) *\\} *\\* * *\\{INTERVAL "
      "'1' DAY *\\} *\\))");
  std::regex dateTruncQuarterEx(
      "( *\\( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn "
      "+CONVERT *\\( *\\{ *fn +TRUNCATE "
      "*\\( *\\(-1 *\\* * *\\( *\\{ *fn +DAYOFYEAR *\\((.+?) *\\) *\\} - 1 *\\) *\\),0 "
      "*\\) *\\}, SQL_BIGINT *\\) *\\} "
      "*\\* * *\\{INTERVAL '1' DAY *\\} *\\) *\\+ * *\\{ *fn +CONVERT *\\( *\\{ *fn "
      "+TRUNCATE *\\( *\\(3 *\\* * *\\( "
      "*\\{ *fn +CONVERT *\\( *\\{ *fn +TRUNCATE *\\( *\\{ *fn +QUARTER *\\((.+?) *\\) "
      "*\\},0 *\\) *\\}, SQL_BIGINT "
      "*\\) *\\} - 1 *\\) *\\),0 *\\) *\\}, SQL_BIGINT *\\) *\\} *\\* * *\\{INTERVAL '1' "
      "MONTH *\\} *\\))");
  std::regex dateTruncMonthEx(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn +CONVERT "
      "*\\( *\\{ *fn +TRUNCATE *\\( "
      "*\\(-1 *\\* * *\\( *\\{ *fn +DAYOFMONTH *\\((.+?) *\\) *\\} - 1 *\\) *\\),0 *\\) "
      "*\\}, SQL_BIGINT\\)\\} \\* "
      "\\{INTERVAL +'1'+DAY\\}\\))");
  std::regex dateTruncWeekEx(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\(-1 *\\* * *\\( "
      "*\\{ *fn +DAYOFWEEK *\\((.+?) "
      "*\\) *\\} - 1 *\\) *\\) *\\* * *\\{INTERVAL '1' DAY *\\} *\\))");
  std::regex dateTruncDayEx(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn +HOUR "
      "*\\((.+?) *\\) *\\} *\\* * "
      "*\\{INTERVAL '1' HOUR *\\} *\\))");
  std::regex dateTruncHourEx(
      "( *\\( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn +HOUR "
      "*\\((.+?) *\\) *\\} *\\* * "
      "*\\{INTERVAL '1' HOUR *\\} *\\) *\\+ * *\\{ *fn +MINUTE *\\((.+?) *\\) *\\} *\\* "
      "* *\\{INTERVAL '1' MINUTE *\\} "
      "*\\))");
  std::regex dateTruncMinuteEx(
      "( *\\( *\\( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn "
      "+HOUR *\\((.+?) *\\) *\\} *\\* "
      "* *\\{INTERVAL '1' HOUR *\\} *\\) *\\+ * *\\{ *fn +MINUTE *\\((.+?) *\\) *\\} "
      "*\\* * *\\{INTERVAL '1' MINUTE "
      "*\\} *\\) *\\+ * *\\{ *fn +SECOND *\\((.+?) *\\) *\\} *\\* * *\\{INTERVAL '1' "
      "SECOND *\\} *\\))");
  std::regex dateTruncYear1Ex(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn +CONVERT "
      "*\\( *\\{ *fn +TRUNCATE *\\( "
      "*\\(-1 *\\* * *\\( *\\{ *fn +DAYOFYEAR *\\((.+?) *\\) *\\} - 1 *\\) *\\),0 *\\) "
      "*\\}, SQL_BIGINT *\\) *\\} *\\* "
      "* *\\{INTERVAL '1' DAY *\\} *\\))");
  std::regex dateTruncQuarter1Ex(
      "( *\\( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn "
      "+CONVERT *\\( *\\{ *fn +TRUNCATE "
      "*\\( *\\(-1 *\\* * *\\( *\\{ *fn +DAYOFYEAR *\\((.+?) *\\) *\\} - 1 *\\) *\\),0 "
      "*\\) *\\}, SQL_BIGINT *\\) *\\} "
      "*\\* * *\\{INTERVAL '1' DAY *\\} *\\) *\\+ * *\\{ *fn +CONVERT *\\( *\\{ *fn "
      "+TRUNCATE *\\( *\\(3 *\\* * *\\( "
      "*\\{ *fn +CONVERT *\\( *\\{ *fn +TRUNCATE *\\( *\\{ *fn +QUARTER *\\((.+?) *\\) "
      "*\\},0 *\\) *\\}, SQL_BIGINT "
      "*\\) *\\} - 1 *\\) *\\),0 *\\) *\\}, SQL_BIGINT *\\) *\\} *\\* * *\\{INTERVAL '1' "
      "MONTH *\\} *\\))");
  std::regex dateTruncMonth1Ex(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\{ *fn +CONVERT "
      "*\\( *\\{ *fn +TRUNCATE *\\( "
      "*\\(-1 *\\* * *\\( *\\{ *fn +DAYOFMONTH *\\((.+?) *\\) *\\} \\- 1 *\\) *\\),0 "
      "*\\) *\\}, SQL_BIGINT *\\) *\\} "
      "*\\* * *\\{INTERVAL '1' DAY *\\} *\\))");
  std::regex dateTruncDay1Ex(
      "( *\\( *\\{ *fn +CONVERT *\\((.+?), SQL_DATE *\\) *\\} *\\+ * *\\(-1 *\\* * *\\( "
      "*\\{ *fn +DAYOFWEEK *\\((.+?) "
      "*\\) *\\} \\- 1 *\\) *\\) *\\* * *\\{INTERVAL '1' DAY *\\} *\\))");

  std::cmatch matches;
  std::string col;

  std::regex dateEx("(\\{ *d *'\\d{4}-\\d{2}-\\d{2}' *\\})");
  std::regex timeEx("(\\{ *t *'\\d{2}:\\d{2}:\\d{2}' *\\})");
  std::regex convertEx("(\\{ *fn +CONVERT *\\( *(.+?) *\\, *\\w{1,} *\\) *\\})");
  std::regex extractEx(
      "(\\{ *fn "
      "+(YEAR|MONTH|DAY|DAYOFMONTH|HOUR|MINUTE|SECOND|QUARTER|DOW|DAYOFWEEK|ISDOW|DOY|"
      "DAYOFYEAR|QUARTERDAY|EPOCH|WEEK) "
      "*\\()");
  std::regex datePrefixEx("(\\{ *d *')");
  std::regex timePrefixEx("(\\{ *t *')");
  std::regex timestampPrefixEx("(\\{ *ts *')");
  std::regex nowEx("(\\{ *fn +(CURDATE|CURRENT_DATE|CURTIME))");
  std::regex currentTimestampEx("(\\{ *fn +CURRENT_TIMESTAMP\\(\\d{1,}\\))");
  std::regex currentTimeEx("(\\{ *fn +CURRENT_TIME\\(\\d{1,}\\))");

  std::regex convertPrefixEx("(\\{ *fn +CONVERT *\\( *)");
  std::regex doubleQuoteEx("(\")");
  std::regex endLineEx("($)");
  std::regex endSemiColonEx("(;$)");
  std::regex limitEx("( +LIMIT +\\d{1,}$)", std::regex::icase);
  std::regex countEx("(SUM *\\(\\{ *fn +CONVERT\\( *1 *, *SQL_BIGINT *\\)\\ *\\}\\))");
  std::regex globalEx("(CREATE +LOCAL +TEMPORARY +TABLE)", std::regex::icase);
  std::regex commitEx("(ON COMMIT PRESERVE ROWS)", std::regex::icase);
  std::regex whiteEx("(\\s)+");
  size_t loc;

  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "Execute");

  /*
  ** MapD doesn't support dynamic parameters other than in binary loads, so for these
  ** other situations, support for parameters must be simulated.  The parameters are
  ** read in and converted to strings as required from the source data type.  The
  ** strings are then substituted as literals for the parameter markers.
  **
  ** NOTE:
  **
  ** In Simba ODBC, the SQL type parameter in SQLBindParameter() determines the data
  ** structure of the passed in parameter. as listed in SqlData.h.  The concise, or 'C'
  *type
  ** argument specified in SQLBindParameter() is ignored.  If the parameter must be
  *converted
  ** from its original value in the APD (Application Parameter Descriptor), Simba does
  ** the conversion automatically.  This behavior seems to be completely undocumented.
  */
  m_results->Reset();
  vector<MAPD_PARAM> paramVec;
  MAPD_PARAM mapd_param;
  ostringstream convert;
  simba_uint32 inputLength;
  const void* inputData;
  int i;

  // The iterator to the current column in the data.
  IParameterSet* inputParamSet = in_inputParamSetIter->GetParameterSet();
  IParamSourceVector inputParamSources;
  IParameterSource* ips;
  int pIndex = 0;
  std::shared_ptr<std::string> str_val;
  simba_unsigned_native pIterSize = in_inputParamSetIter->GetParameterSetCount();
  std::shared_ptr<TColumnData> tcoldata;
  std::shared_ptr<TColumn> pTcol;
  std::vector<TColumn> tcolVec;
  std::tm tm_struct;
  time_t t;

  /*
  **  Nothing in the query?  Treat as no-op.
  */
  if (m_query.length() == 0)
    return;

  DEBUG_LOG(m_log,
            "OmniSci::ODBCDriver",
            "ULQueryExecutor",
            "Execute One query:",
            m_query.c_str());

  /*
  char queryString[1000], q1[1000], *q = &q1[0];
  strcpy(queryString, m_query.c_str());
  sprintf(q1, "String passed from app: %s", queryString);

  for (i = 0; i < strlen(queryString); i++)
  {
          sprintf(q, "%02x ", queryString[i]);
          q += 3;
  }

  DEBUG_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "Execute (string dump)", q1);
  */
  std::string query;
  if (conn_->remove_placeholder_schema_) {
    remove_schema_placeholder(query, m_query);
  } else {
    query = m_query;
  }
  boost::trim(query);

  // tcolVec.reserve(m_paramCount);
  for (i = 0; i < m_paramCount; i++) {
    pTcol = std::shared_ptr<TColumn>(new TColumn());
    tcolVec.push_back(*pTcol);
  }

  /*
  ** If the query contains dynamic parameters, and the parameter set size is greater then
  ** zero, use binary loads to insert the data.
  */
  if (m_isParameterized) {
    if (pIterSize > 1) {
      while (in_inputParamSetIter->Next()) {
        inputParamSet->GetParamSources(inputParamSources);
        for (i = 0; i < m_paramCount; i++) {
          ips = inputParamSources[i];
          if (ips->IsNull()) {
            tcolVec[i].nulls.push_back(true);
            inputLength = 0;
            inputData = "";
          } else {
            tcolVec[i].nulls.push_back(false);
            inputData = ips->GetInputData(inputLength);
          }
          switch (ips->GetSqlType()) {
            case SQL_CHAR:
            case SQL_VARCHAR: {
              const simba_char* cStr = reinterpret_cast<const simba_char*>(inputData);
              tcolVec[i].data.str_col.push_back(std::string(cStr, cStr + inputLength));
              break;
            }
            case SQL_BIT: {
              const simba_uint8* simbaInt =
                  reinterpret_cast<const simba_uint8*>(inputData);
              tcolVec[i].data.int_col.push_back(*simbaInt);
              break;
            }
            case SQL_SMALLINT: {
              if (ips->IsUnsigned()) {
                const simba_uint16* simbaInt =
                    reinterpret_cast<const simba_uint16*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              } else {
                const simba_int16* simbaInt =
                    reinterpret_cast<const simba_int16*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              }
              break;
            }
            case SQL_INTEGER: {
              if (ips->IsUnsigned()) {
                const simba_uint32* simbaInt =
                    reinterpret_cast<const simba_uint32*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              } else {
                const simba_int32* simbaInt =
                    reinterpret_cast<const simba_int32*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              }
              break;
            }
            case SQL_BIGINT: {
              if (ips->IsUnsigned()) {
                const simba_uint64* simbaInt =
                    reinterpret_cast<const simba_uint64*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              } else {
                const simba_int64* simbaInt =
                    reinterpret_cast<const simba_int64*>(inputData);
                tcolVec[i].data.int_col.push_back(*simbaInt);
              }
              break;
            }
            case SQL_FLOAT:
            case SQL_DOUBLE:
            case SQL_REAL: {
              const simba_double64* sDouble =
                  reinterpret_cast<const simba_double64*>(inputData);
              tcolVec[i].data.real_col.push_back(*sDouble);
              break;
            }
            case SQL_NUMERIC:
            case SQL_DECIMAL: {
              const TDWExactNumericType* tdwNumeric =
                  reinterpret_cast<const TDWExactNumericType*>(inputData);
              tcolVec[i].data.real_col.push_back(tdwNumeric->GetDouble());
              break;
            }
            case SQL_TIMESTAMP:
            case SQL_TYPE_TIMESTAMP: {
              const TDWTimestamp* ts = reinterpret_cast<const TDWTimestamp*>(inputData);
              tm_struct.tm_year = ts->Year;
              tm_struct.tm_mon = ts->Month;
              tm_struct.tm_mday = ts->Day;
              tm_struct.tm_hour = ts->Hour;
              tm_struct.tm_min = ts->Minute;
              tm_struct.tm_sec = ts->Second;
              t = mktime(&tm_struct);
              tcolVec[i].data.int_col.push_back(static_cast<int64_t>(t));
              break;
            }
            case SQL_DATE:
            case SQL_TYPE_DATE: {
              const TDWDate* dt = reinterpret_cast<const TDWDate*>(inputData);
              tm_struct.tm_year = dt->Year;
              tm_struct.tm_mon = dt->Month;
              tm_struct.tm_mday = dt->Day;
              tm_struct.tm_hour = 0;
              tm_struct.tm_min = 0;
              tm_struct.tm_sec = 0;
              t = mktime(&tm_struct);
              tcolVec[i].data.int_col.push_back(static_cast<int64_t>(t));
              break;
            }
            case SQL_TIME:
            case SQL_TYPE_TIME: {
              const TDWTime* tm = reinterpret_cast<const TDWTime*>(inputData);
              tm_struct.tm_year = 0;
              tm_struct.tm_mon = 0;
              tm_struct.tm_mday = 0;
              tm_struct.tm_hour = tm->Hour;
              tm_struct.tm_min = tm->Minute;
              tm_struct.tm_sec = tm->Second;
              t = mktime(&tm_struct);
              tcolVec[i].data.int_col.push_back(static_cast<int64_t>(t));
              break;
            }
            default:
              // should not happen
              break;
          }
        }
        in_paramSetStatusSet->SetStatus(in_inputParamSetIter->GetParameterSetIndex(),
                                        DSI_PARAMSET_SUCCESS);
      }
      conn_->m_client->load_table_binary_columnar(insert_table_name_, tcolVec);
      tcolVec.clear();
      return;
    } else {
      /*
      ** Simba conveniently provides at least one parameter set to iterate through, even
      ** if there are no parameters in the query.
      */
      in_inputParamSetIter->Next();
      {
        inputParamSet->GetParamSources(inputParamSources);
        for (i = 0; i < m_paramCount; i++) {
          convert.clear();
          convert.str("");
          ips = inputParamSources[i];
          if (ips->IsPushedValue()) {
            std::shared_ptr<std::string> p = m_pushedParams.front().value;
            std::string* str = reinterpret_cast<std::string*>(p.get());
            mapd_param.value = *str;
            mapd_param.stringValue = m_pushedParams.front().stringValue;
            paramVec.push_back(mapd_param);
            m_pushedParams.pop();
            continue;
          } else
            inputData = ips->GetInputData(inputLength);
          if (ips->IsNull()) {
            mapd_param.value = "NULL";
            mapd_param.stringValue = "";
            paramVec.push_back(mapd_param);
            continue;
          }
          switch (ips->GetSqlType()) {
            case SQL_CHAR:
            case SQL_VARCHAR: {
              const simba_char* cStr = reinterpret_cast<const simba_char*>(inputData);
              if (conn_->quote_escape_on_insert_text_ == true) {
                // note - quote_escape clears the contents of mapd_param.value
                // before copying/assigning to it.
                quote_escape(std::string(cStr, cStr + inputLength), mapd_param.value);
              } else {
                mapd_param.value = std::string(cStr, cStr + inputLength);
              }
              mapd_param.stringValue = "'";
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_BIT: {
              if (ips->IsUnsigned()) {
                const simba_uint8* simbaInt =
                    reinterpret_cast<const simba_uint8*>(inputData);
                convert << *simbaInt;
                mapd_param.value = convert.str();

              } else {
                const simba_int8* simbaInt =
                    reinterpret_cast<const simba_int8*>(inputData);
                convert << *simbaInt;
                mapd_param.value = convert.str();
              }
              mapd_param.stringValue = "";
              mapd_param.value = convert.str();
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_SMALLINT: {
              if (ips->IsUnsigned()) {
                const simba_uint16* simbaInt =
                    reinterpret_cast<const simba_uint16*>(inputData);
                convert << *simbaInt;
              } else {
                const simba_int16* simbaInt =
                    reinterpret_cast<const simba_int16*>(inputData);
                convert << *simbaInt;
              }
              mapd_param.stringValue = "";
              mapd_param.value = convert.str();
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_INTEGER: {
              if (ips->IsUnsigned()) {
                const simba_uint32* simbaInt =
                    reinterpret_cast<const simba_uint32*>(inputData);
                convert << *simbaInt;
              } else {
                const simba_int32* simbaInt =
                    reinterpret_cast<const simba_int32*>(inputData);
                convert << *simbaInt;
              }
              mapd_param.stringValue = "";
              mapd_param.value = convert.str();
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_BIGINT: {
              if (ips->IsUnsigned()) {
                const simba_uint64* simbaInt =
                    reinterpret_cast<const simba_uint64*>(inputData);
                convert << *simbaInt;
              } else {
                const simba_int64* simbaInt =
                    reinterpret_cast<const simba_int64*>(inputData);
                convert << *simbaInt;
              }
              mapd_param.stringValue = "";
              mapd_param.value = convert.str();
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_REAL: {
              const simba_double32* sFloat =
                  reinterpret_cast<const simba_double32*>(inputData);
              convert << *sFloat;
              mapd_param.stringValue = "";
              mapd_param.value = to_string(*sFloat);
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_DOUBLE:
            case SQL_FLOAT: {
              const simba_double64* sDouble =
                  reinterpret_cast<const simba_double64*>(inputData);
              mapd_param.stringValue = "";
              mapd_param.value = boost::lexical_cast<std::string>(*sDouble);
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_NUMERIC:
            case SQL_DECIMAL: {
              const TDWExactNumericType* tdwNumeric =
                  reinterpret_cast<const TDWExactNumericType*>(inputData);
              mapd_param.value = tdwNumeric->ToString();
              mapd_param.stringValue = "'";
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_TIMESTAMP:
            case SQL_TYPE_TIMESTAMP: {
              const TDWTimestamp* ts = reinterpret_cast<const TDWTimestamp*>(inputData);
              mapd_param.stringValue = "'";
              mapd_param.value = ts->ToString();
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_DATE:
            case SQL_TYPE_DATE: {
              const TDWDate* dt = reinterpret_cast<const TDWDate*>(inputData);
              mapd_param.value = dt->ToString();
              mapd_param.stringValue = "'";
              paramVec.push_back(mapd_param);
              break;
            }
            case SQL_TIME:
            case SQL_TYPE_TIME: {
              const TDWTime* tm = reinterpret_cast<const TDWTime*>(inputData);
              mapd_param.value = tm->ToString();
              mapd_param.stringValue = "'";
              paramVec.push_back(mapd_param);
              break;
            }
            default:
              // should not happen
              break;
          }
        }
      }
      // Indicate that this parameter set was successful. Depending on the driver and
      // datasource, if there are multiple parameter sets and there is an error in one
      // set, the driver may continue to process other sets or stop, and each set should
      // be marked as successful or not. Throwing an exception automatically marks
      // subsequent sets as not successful.
      in_paramSetStatusSet->SetStatus(in_inputParamSetIter->GetParameterSetIndex(),
                                      DSI_PARAMSET_SUCCESS);
    }
  }

  // The SQL passed from ULDataEngine has been 'standardized'
  // (see - ULDataEngine::Prepare) such that
  // white space(s) replaced with a single space, spaces around
  // '(', ')' and ',' have been removed.
  DEBUG_LOG(m_log,
            "OmniSci::ODBCDriver",
            "ULQueryExecutor",
            "Execute initial query: ",
            query.c_str());

  process_for_power_bi_date_case(query);

  OmniSci_utils::date_component_fn_translate(query);

  // Remove any double quotes from the query.
  query = regex_replace(query, doubleQuoteEx, "");

  DEBUG_LOG(
      m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "Execute query: ", query.c_str());

  for (int k = 0; k < m_paramCount; k++) {
    if (std::regex_search(query, m, qEx1)) {
      query =
          std::regex_replace(query,
                             qEx1,
                             "(" + paramVec[pIndex].stringValue + paramVec[pIndex].value +
                                 paramVec[pIndex].stringValue,
                             std::regex_constants::format_first_only);
      pIndex++;
      continue;
    }
    if (std::regex_search(query, m, qEx2)) {
      query = std::regex_replace(query,
                                 qEx2,
                                 paramVec[pIndex].stringValue + paramVec[pIndex].value +
                                     paramVec[pIndex].stringValue + ",",
                                 std::regex_constants::format_first_only);
      pIndex++;
      continue;
    }
    if (std::regex_search(query, m, qEx3)) {
      query = std::regex_replace(query,
                                 qEx3,
                                 paramVec[pIndex].stringValue + paramVec[pIndex].value +
                                     paramVec[pIndex].stringValue + ")",
                                 std::regex_constants::format_first_only);
      pIndex++;
      continue;
    }
  }

  /*
  ** BEGIN QUERY OPTIMIZATION SECTION
  **
  ** This section of code seeks to improve performance by discovering compute-intensive
  ** code and replacing with a simpler version.
  */
  std::string trunc;

  if (std::regex_search(query.c_str(), matches, dateTruncQuarterEx)) {
    trunc = " DATE_TRUNC(QUARTER, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncQuarterEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncQuarter1Ex)) {
    trunc = " DATE_TRUNC(QUARTER, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncQuarter1Ex, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncMinuteEx)) {
    trunc = " DATE_TRUNC(MINUTE, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncMinuteEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncYearEx)) {
    trunc = " DATE_TRUNC(YEAR, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncYearEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncMonthEx)) {
    trunc = " DATE_TRUNC(MONTH, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncMonthEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncWeekEx)) {
    trunc = " DATE_TRUNC(WEEK, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncWeekEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncDayEx)) {
    trunc = " DATE_TRUNC(DAY, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncDayEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncHourEx)) {
    trunc = " DATE_TRUNC(HOUR, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncHourEx, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncYear1Ex)) {
    trunc = " DATE_TRUNC(YEAR, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncYear1Ex, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncMonth1Ex)) {
    trunc = " DATE_TRUNC(MONTH, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncMonth1Ex, trunc);
  }

  if (std::regex_search(query.c_str(), matches, dateTruncDay1Ex)) {
    trunc = " DATE_TRUNC(DAY, ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc += ")";
    query = std::regex_replace(query, dateTruncDay1Ex, trunc);
  }

  /*
  ** END query OPTIMIZATION SECTION
  */
  if (regex_search(query, dateEx))
    query = regex_replace(query, datePrefixEx, "'");
  if (regex_search(query, timeEx))
    query = regex_replace(query, timePrefixEx, "'");

  query = std::regex_replace(query, countEx, "count(*)");

  if (regex_search(query, convertEx)) {
    query = regex_replace(query, convertPrefixEx, "cast ( ");
    for (size_t index = 0; index < tc_size; index++)
      query = regex_replace(query, regex(tc[index].odbcEx), tc[index].sql);
  }
  if (regex_search(query, extractEx)) {
    for (size_t index = 0; index < ec_size; index++)
      query = regex_replace(query, regex(ec[index].odbcEx), ec[index].sql);
  }

  //  If the extract query is extract (dow), add 1 to the result to
  //  conform with ODBC standards.
  loc = query.find("extract (dow from ");
  while (loc != std::string::npos) {
    auto loc1 = query.find(")", loc);
    if (loc1 != std::string::npos)
      query.insert(loc1 + 1, "+1");
    loc = query.find("extract(dow from ");
  }

  loc = query.find("extract (isodow from ");
  while (loc != std::string::npos) {
    auto loc1 = query.find(")", loc);
    if (loc1 != std::string::npos)
      query.insert(loc1 + 1, "+1");
    loc = query.find("extract(isodow from ");
  }

  query = std::regex_replace(query, nowEx, "now");
  query = std::regex_replace(query, currentTimestampEx, "now\\(\\)");
  query = std::regex_replace(query, currentTimeEx, "now \\(\\)");

  while (std::regex_search(query.c_str(), matches, dayNameEx)) {
    trunc = "case extract (dow from ";
    trunc += std::string(matches[2].first, matches[2].second);
    trunc +=
        ")  when 0 then 'Sunday' when 1 then 'Monday' when 2 then 'Tuesday' when 3 then "
        "'Wednesday' when 4 then "
        "'Thursday' when 5 then 'Friday' when 6 then 'Saturday' else 'Null' end";
    query = std::regex_replace(
        query, dayNameEx, trunc, std::regex_constants::format_first_only);
  }

  // The "max rows" configuration attribute also gets added as a LIMIT contraint for
  // SELECT queries.
  if (is_select(command_type_) && conn_->m_maxRows > 0) {
    try {
      if (!std::regex_search(query, limitEx)) {
        query = regex_replace(query, endSemiColonEx, "");
        query.append(" LIMIT " + std::to_string(conn_->m_maxRows));
      }
    } catch (std::regex_error& e) {
      std::cout << "Invalid EX " << e.what() << std::endl;
    }
  }

  DEBUG_LOG(m_log,
            "OmniSci::ODBCDriver",
            "ULQueryExecutor",
            "Execute",
            ("converted query: " + query).c_str());
  //	std::cout << "converted query: " << query << std::endl;

  TQueryResult result;
  std::string nonce;

  query = regex_replace(query, endSemiColonEx, "");

  conn_->m_client->sql_execute(result,
                               query + (is_select(command_type_) ? "" : ";"),
                               false,
                               nonce,
                               conn_->m_maxRows);
  if (is_select(command_type_)) {
    if (!m_isPrepared) {
      m_results->EraseResult(0);
    }
    m_results->AddResult(new ULResultSet(m_log, result.row_set));
  } else {
    // DDL statements typically return -1 (ROW_COUNT_UNKNOWN), while DML statements return
    // the number of rows affected by the DML statement.
    if (!m_isPrepared) {
      m_results->EraseResult(0);
    }
    if (is_insert(command_type_)) {
      m_results->AddResult(new DSISimpleRowCountResult((simba_unsigned_native)1));
    } else {
      m_results->AddResult(new DSISimpleRowCountResult((simba_unsigned_native)-1));
    }
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULQueryExecutor::ExecuteBulk(
    IWarningListener& /*in_warningListener*/,
    const std::vector<IBulkParameterProcessor*>& /*in_inputProcessors*/,
    Simba::DSI::IParameterSetIter& /*in_outputParamSetIter*/,
    Simba::DSI::IParameterSetStatusSet& /*in_paramSetStatusSet*/) {
  DSITHROW_INVALID_OPR("ExecuteBulk");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
Simba::DSI::IResults* ULQueryExecutor::GetResults() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "GetResults");

  // Note that GetResults() will be called BEFORE execution to retrieve metadata. If your
  // data source cannot return metadata before execution, simply create an empty result
  // set with no columns at prepare time, and then create the proper columns at execution
  // time. Note that some applications may have problems with the lack of metadata,
  // however ODBC states that applications should not rely on metadata at prepare. You
  // should test to determine if any key applications have problems if you cannot return
  // metadata until execution.

  return m_results.Get();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
simba_uint16 ULQueryExecutor::GetNumParams() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULQueryExecutor", "GetNumParams");

  return m_paramCount;
}

void ULQueryExecutor::set_select_meta_data(TRowSet& row_set) {
  TRowDescriptor trow_descriptor;
  std::string schema_modified_query;
  try {
    if (conn_->remove_placeholder_schema_) {
      remove_schema_placeholder(schema_modified_query, m_query);
      conn_->m_client->sql_validate(trow_descriptor, schema_modified_query);
    } else {
      conn_->m_client->sql_validate(trow_descriptor, m_query);
    }
  } catch (Simba::Support::ErrorException&) {
    // This is called for the SQLPrepare and the qeury
    // hasn't gone through all of the ODBC side check and may fail
    // when it shouldn't
    std::string param =
        "Warning couldn't get meta data for query [" + schema_modified_query + "]";
    m_log->LogWarning("OmniSci::ODBCDriver", "set_select_meta_data", "", param.c_str());
  }
  row_set.__set_row_desc(trow_descriptor);
}
