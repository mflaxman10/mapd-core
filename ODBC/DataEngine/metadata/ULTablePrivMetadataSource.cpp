// =================================================================================================
///  @file ULTablePrivMetadataSource.cpp
///
///  Implementation of the class ULTablePrivMetadataSource
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULTablePrivMetadataSource.h"
#include <algorithm>
#include <boost/core/ignore_unused.hpp>
#include <locale>
#include "BadColumnException.h"
#include "DSITypeUtilities.h"
#include "IColumn.h"
#include "PersistentClient.h"
#include "SqlData.h"
#include "SqlDataTypeUtilities.h"
#include "TypeDefines.h"
#include "ULConnection.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULTablePrivMetadataSource::ULTablePrivMetadataSource(
    DSIMetadataRestrictions& in_restrictions,
    std::string table,
    std::shared_ptr<PersistentClient> client,
    std::string catalog,
    std::string schema)
    : DSIMetadataSource(in_restrictions), m_hasStartedFetch(false) {
  boost::ignore_unused(schema);
  InitializeData(table, client, catalog);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULTablePrivMetadataSource::~ULTablePrivMetadataSource() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULTablePrivMetadataSource::CloseCursor() {
  m_hasStartedFetch = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULTablePrivMetadataSource::GetMetadata(DSIOutputMetadataColumnTag in_columnTag,
                                            SqlData* in_data,
                                            simba_signed_native in_offset,
                                            simba_signed_native in_maxSize) {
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

    case DSI_GRANTOR_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_grantor, in_data, in_offset, in_maxSize);
    }
    case DSI_GRANTEE_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_grantee, in_data, in_offset, in_maxSize);
    }
    case DSI_PRIVILEGE_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_privilege, in_data, in_offset, in_maxSize);
    }
    case DSI_ISGRANTABLE_COLUMN_TAG: {
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_rowItr->m_isGrantable, in_data, in_offset, in_maxSize);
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

void ULTablePrivMetadataSource::PassdownFilters(
    std::vector<Simba::DSI::DSIMetadataFilter*>& in_filters) {
  boost::ignore_unused(in_filters);
  // for (auto filter : in_filters)
  // std::cout << filter << std::endl;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULTablePrivMetadataSource::Move(DSIDirection in_direction,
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
void ULTablePrivMetadataSource::InitializeData(std::string table,
                                               std::shared_ptr<PersistentClient> client,
                                               std::string catalog) {
  m_columns.reserve(5);
  ColumnInfo info;
  std::vector<TDBObject> db_objects;
  std::vector<std::string> users;
  std::vector<std::string> roles;

  simba_wstring privStr[4] = {L"SELECT", L"INSERT", L"CREATE", L"TRUNCATE"};

  db_objects.reserve(4);

  std::vector<std::string> tables;
  client->get_users(users);
  if (table.length() == 0)
    client->get_tables(tables);
  else
    tables.push_back(table);

  for (std::string& table_name : tables) {
    if (table_name.length() == 0) {
      continue;
    }

    std::transform(table_name.begin(), table_name.end(), table_name.begin(), [](char c) {
      return static_cast<char>(::tolower(c));
    });
    client->get_db_object_privs(db_objects, table_name);

    for (auto& db_object : db_objects) {
      if (db_object.privilegeObjectType != TDBObjectType::TableDBObjectType)
        continue;

      info.Reset();
      std::transform(db_object.objectName.begin(),
                     db_object.objectName.end(),
                     db_object.objectName.begin(),
                     [](char c) { return static_cast<char>(::tolower(c)); });
      if (db_object.objectName == "super") {
        db_object.objectName = table_name;
      }
      if (db_object.objectName != table_name) {
        continue;
      }
      /*
      ** The grantor is currently not known.
      */
      info.Reset();
      info.m_tableCatalog = "";
      info.m_tableSchema = catalog;  // Currently the schema is defined as the database.
      info.m_tableName = simba_wstring(db_object.objectName);
      info.m_grantee = simba_wstring(db_object.grantee);
      info.m_grantor = "";
      info.m_isGrantable = L"NO";
      for (int i = 0; i < 4; i++) {
        if (db_object.privs[i] == true) {
          info.m_privilege = privStr[i];
          m_columns.push_back(info);
        }
      }
    }
  }
}
