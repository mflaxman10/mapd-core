// =================================================================================================
///  @file ULColumnsMetadataSource.cpp
///
///  Implementation of the class ULColumnsMetadataSource
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULColumnsMetadataSource.h"
#include "PersistentClient.h"
#include "ULConnection.h"

#include <boost/core/ignore_unused.hpp>
#include <boost/numeric/conversion/cast.hpp>
#include "BadColumnException.h"
#include "DSITypeUtilities.h"
#include "IColumn.h"
#include "SqlData.h"
#include "SqlDataTypeUtilities.h"
#include "TypeDefines.h"
#include "Utils/Regexp.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULColumnsMetadataSource::ULColumnsMetadataSource(DSIMetadataRestrictions& in_restrictions,
                                                 std::string table,
                                                 std::shared_ptr<PersistentClient> client,
                                                 simba_wstring catalog,
                                                 simba_wstring schema)
    : DSIMetadataSource(in_restrictions), m_hasStartedFetch(false) {
  InitializeData(table, client, catalog, schema);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULColumnsMetadataSource::~ULColumnsMetadataSource() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULColumnsMetadataSource::CloseCursor() {
  m_hasStartedFetch = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULColumnsMetadataSource::GetMetadata(DSIOutputMetadataColumnTag in_columnTag,
                                          SqlData* in_data,
                                          simba_signed_native in_offset,
                                          simba_signed_native in_maxSize) {
  simba_wstring catlog = L"simba_catalog";
  simba_wstring schema = L"simba_schema";

  switch (in_columnTag) {
    case DSI_CATALOG_NAME_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_tableCatalog, in_data, in_offset, in_maxSize);
    }

    case DSI_SCHEMA_NAME_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_tableSchema, in_data, in_offset, in_maxSize);
    }

    case DSI_TABLE_NAME_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_tableName, in_data, in_offset, in_maxSize);
    }

    case DSI_COLUMN_NAME_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_columnName, in_data, in_offset, in_maxSize);
    }

    case DSI_DATA_TYPE_COLUMN_TAG: {
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = m_rowItr->m_dataType;
      return false;
    }

    case DSI_DATA_TYPE_NAME_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_typeName, in_data, in_offset, in_maxSize);
    }

    case DSI_COLUMN_SIZE_COLUMN_TAG: {
      *reinterpret_cast<simba_int32*>(in_data->GetBuffer()) = m_rowItr->m_columnSize;
      return false;
    }

    case DSI_BUFFER_LENGTH_COLUMN_TAG: {
      *reinterpret_cast<simba_int32*>(in_data->GetBuffer()) = m_rowItr->m_bufferLength;
      return false;
    }

    case DSI_DECIMAL_DIGITS_COLUMN_TAG: {
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = m_rowItr->m_decimalDigits;
      return false;
    }

    case DSI_NUM_PREC_RADIX_COLUMN_TAG: {
      if (m_rowItr->m_dataType == SQL_NUMERIC || m_rowItr->m_dataType == SQL_DECIMAL) {
        *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = NUMPREC_EXACT;
      } else {
        in_data->SetNull(true);
      }

      return false;
    }

    case DSI_NULLABLE_COLUMN_TAG: {
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = m_rowItr->m_nullable;
      return false;
    }

    case DSI_REMARKS_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_remarks, in_data, in_offset, in_maxSize);
    }

    case DSI_COLUMN_DEF_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_columnDef, in_data, in_offset, in_maxSize);
    }

    case DSI_SQL_DATA_TYPE_COLUMN_TAG: {
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = m_rowItr->m_dataType;
      return false;
    }

    case DSI_SQL_DATETIME_SUB_COLUMN_TAG: {
      if (SqlDataTypeUtilitiesSingleton::GetInstance()->IsDatetimeType(
              m_rowItr->m_dataType) ||
          SqlDataTypeUtilitiesSingleton::GetInstance()->IsIntervalType(
              m_rowItr->m_dataType)) {
        *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) =
            SqlDataTypeUtilitiesSingleton::GetInstance()->GetIntervalCodeFromConciseType(
                m_rowItr->m_dataType);
      } else {
        in_data->SetNull(true);
      }

      return false;
    }

    case DSI_CHAR_OCTET_LENGTH_COLUMN_TAG: {
      if (SqlDataTypeUtilitiesSingleton::GetInstance()->IsCharacterOrBinaryType(
              m_rowItr->m_dataType)) {
        *reinterpret_cast<simba_int32*>(in_data->GetBuffer()) = m_rowItr->m_bufferLength;
      } else {
        in_data->SetNull(true);
      }

      return false;
    }

    case DSI_ORDINAL_POSITION_COLUMN_TAG: {
      *reinterpret_cast<simba_int32*>(in_data->GetBuffer()) = m_rowItr->m_ordinalPosition;
      return false;
    }

    case DSI_IS_NULLABLE_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_isNullable, in_data, in_offset, in_maxSize);
    }

    case DSI_USER_DATA_TYPE_COLUMN_TAG: {
      // Custom column for custom user data types. Return UDT_STANDARD_SQL_TYPE always
      // since UltraLight does not support any custom user data types.
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) = UDT_STANDARD_SQL_TYPE;
      return false;
    }

    default: {
      // This shouldn't happen as this will be caught in the ODBC layer, however for
      // safety put an exception here.
      DSITHROWEX1(BadColumnException,
                  L"InvalidColumnNum",
                  NumberConverter::ConvertInt32ToWString(in_columnTag));
    }
  }
}

void ULColumnsMetadataSource::PassdownFilters(
    std::vector<Simba::DSI::DSIMetadataFilter*>& in_filters) {
  for (auto filter : in_filters)
    std::cout << filter << std::endl;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULColumnsMetadataSource::Move(DSIDirection in_direction,
                                   simba_signed_native in_offset) {
  boost::ignore_unused(in_offset);
  if (DSI_DIR_NEXT != in_direction) {
    ULTHROWGEN(L"MDResultSetTraverseDirNotSupported");
  }

  if (!m_hasStartedFetch) {
    m_hasStartedFetch = true;
    m_rowItr = m_columns.begin();
  } else {
    ++m_rowItr;
  }

  return (m_rowItr < m_columns.end());
}

// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULColumnsMetadataSource::InitializeData(std::string table,
                                             std::shared_ptr<PersistentClient> client,
                                             simba_wstring catalog,
                                             simba_wstring schema) {
  m_columns.reserve(3);
  ColumnInfo info;

  std::vector<std::string> thrift_ref_tables;
  TRowDescriptor row_descriptor;
  TTableDetails table_details;
  std::vector<std::string> thrift_tables;
  client->get_tables(thrift_ref_tables);
  if (table.empty()) {  // add all of the tables
    thrift_tables = thrift_ref_tables;
  } else {  // only add the tables the match using SQL wildcards
    for (std::string ref_table : thrift_ref_tables) {
      if (regexp_like(ref_table.c_str(),
                      boost::numeric_cast<int>(ref_table.length()),
                      table.c_str(),
                      boost::numeric_cast<int>(table.length()),
                      '\\'))
        thrift_tables.push_back(ref_table);
    }
  }

  for (const auto& tname : thrift_tables) {
    client->get_table_details(table_details, tname);
    row_descriptor = table_details.row_desc;

    info.Reset();
    int ordinal_position = 0;
    for (const auto& swift_column : row_descriptor) {
      ++ordinal_position;
      TColumnType col = swift_column;
      TTypeInfo typeInfo = col.col_type;
      /*		std::cout << "Name: " << col.col_name << std::endl;
                      std::cout << "Src_name" << col.src_name << std::endl;
                      std::cout << "Nullable: " << typeInfo.nullable <<
         std::endl;
                      std::cout << "Precision: " << typeInfo.precision <<
         std::endl;
                      std::cout << "Scale: " << typeInfo.scale << std::endl;
                      std::cout << "Type: " << typeInfo.type << std::endl;

                      simba_int16 dataType;
                      simba_wstring dataTypeStr;
                      */
      switch (typeInfo.type) {
        case TDatumType::STR: {
          info.m_dataType = SQL_VARCHAR;
          info.m_bufferLength = info.m_columnSize = MAX_VARCHAR_LEN;
          info.m_decimalDigits = 0;
          info.m_typeName = "VARCHAR";
          break;
        }
        case TDatumType::SMALLINT: {
          info.m_dataType = SQL_SMALLINT;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 5;
          info.m_typeName = "SMALLINT";
          break;
        }
        case TDatumType::INT: {
          info.m_dataType = SQL_INTEGER;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 10;
          break;
        }
        case TDatumType::BIGINT: {
          info.m_dataType = SQL_BIGINT;
          info.m_decimalDigits = info.m_bufferLength = 0;
          info.m_columnSize = 20;
          info.m_typeName = "BIGINT";
          break;
        }
        case TDatumType::FLOAT:
        case TDatumType::DOUBLE: {
          info.m_dataType = SQL_FLOAT;
          info.m_decimalDigits = 15;
          info.m_bufferLength = 0;
          info.m_columnSize = 15;
          info.m_typeName = "FLOAT";
          break;
        }
        case TDatumType::DECIMAL: {
          info.m_dataType = SQL_DECIMAL;
          info.m_decimalDigits = boost::numeric_cast<simba_int16>(typeInfo.scale);
          info.m_bufferLength = typeInfo.precision + 2;
          info.m_columnSize = typeInfo.precision;
          info.m_typeName = "DECIMAL";
          break;
        }
        case TDatumType::TIME: {
          info.m_dataType = SQL_TYPE_TIME;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 8;
          info.m_typeName = "TIME";
          break;
        }
        case TDatumType::TIMESTAMP: {
          info.m_dataType = SQL_TYPE_TIMESTAMP;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 19 + typeInfo.precision;
          info.m_decimalDigits = boost::numeric_cast<simba_int16>(typeInfo.precision);
          info.m_typeName = "TIMESTAMP";
          break;
        }
        case TDatumType::DATE: {
          info.m_dataType = SQL_TYPE_DATE;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 10;
          info.m_typeName = "DATE";
          break;
        }
        case TDatumType::BOOL: {
          info.m_dataType = SQL_BIT;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 1;
          info.m_typeName = "BIT";
          break;
        }
        case TDatumType::INTERVAL_YEAR_MONTH:
          info.m_dataType = SQL_INTERVAL_YEAR_TO_MONTH;
          info.m_decimalDigits = 0;
          info.m_bufferLength = info.m_columnSize = 0;
          info.m_typeName = "INTERVAL_YEAR_TO_MONTH";
          break;
        case TDatumType::INTERVAL_DAY_TIME:
          info.m_dataType = SQL_INTERVAL_DAY_TO_SECOND;
          info.m_decimalDigits = 0;
          info.m_bufferLength = 0;
          info.m_columnSize = 0;
          info.m_typeName = "INTERVAL_DAY_TO_SECOND";
          break;
        case TDatumType::POINT:
        case TDatumType::LINESTRING:
        case TDatumType::POLYGON:
        case TDatumType::MULTIPOLYGON:
          info.m_dataType = SQL_VARCHAR;
          info.m_bufferLength = info.m_columnSize = MAX_VARCHAR_LEN;
          info.m_decimalDigits = 0;
      }
      info.m_tableCatalog = catalog;
      info.m_tableSchema = schema;
      info.m_tableName = simba_wstring(tname);
      info.m_columnName = simba_wstring(col.col_name);
      info.m_nullable = typeInfo.nullable == true ? 1 : 0;
      info.m_remarks = L"";
      info.m_columnDef.Clear();
      info.m_ordinalPosition = ordinal_position;
      info.m_isNullable = typeInfo.nullable ? "YES" : "NO";
      m_columns.push_back(info);
    }
  }
}
