// =================================================================================================
///  @file ULTablesMetadataSource.cpp
///
///  Implementation of the class ULTablesMetadataSource
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "gen-cpp/MapD.h"
#include <thrift/Thrift.h>
#include "ULTablesMetadataSource.h"

#include "BadColumnException.h"
#include "DSITypeUtilities.h"
#include "SqlData.h"
#include "SqlDataTypeUtilities.h"
#include "TypeDefines.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULTablesMetadataSource::ULTablesMetadataSource(DSIMetadataRestrictions& in_restrictions, boost::shared_ptr<MapDClient>client, 
	TSessionId sessionId, simba_wstring catalog, simba_wstring schema) :
    DSIMetadataSource(in_restrictions),
    m_hasStartedFetch(false)
{
	InitializeData(client, sessionId, catalog, schema);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULTablesMetadataSource::~ULTablesMetadataSource()
{
    ; // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULTablesMetadataSource::CloseCursor()
{
    m_hasStartedFetch = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULTablesMetadataSource::GetMetadata(
    DSIOutputMetadataColumnTag in_columnTag, 
    SqlData* in_data, 
    simba_signed_native in_offset,
    simba_signed_native in_maxSize)
{
    switch (in_columnTag)
    {
        case DSI_CATALOG_NAME_COLUMN_TAG:
        {
			return DSITypeUtilities::OutputWVarCharStringData(
				&m_rowItr->m_catalog,
				in_data,
				in_offset,
				in_maxSize);
        }

        case DSI_SCHEMA_NAME_COLUMN_TAG:
        {
			return DSITypeUtilities::OutputWVarCharStringData(
				&m_rowItr->m_schema,
				in_data,
				in_offset,
				in_maxSize);
        }

        case DSI_TABLE_NAME_COLUMN_TAG:
        {
			return DSITypeUtilities::OutputWVarCharStringData(
				&m_rowItr->m_tableName,
				in_data,
				in_offset,
				in_maxSize);
        }

        case DSI_TABLE_TYPE_COLUMN_TAG:
        {
			simba_wstring value(L"TABLE");

            return DSITypeUtilities::OutputWVarCharStringData(
                &m_rowItr->m_tableType, 
                in_data, 
                in_offset, 
                in_maxSize);
        }

        case DSI_REMARKS_COLUMN_TAG:
        {
			return DSITypeUtilities::OutputWVarCharStringData(
				&m_rowItr->m_remarks,
				in_data,
				in_offset,
				in_maxSize);
        }

        default:
        {
            // This shouldn't happen as this will be caught in the ODBC layer, however for safety
            // put an exception here.
            DSITHROWEX1(
                BadColumnException, 
                L"InvalidColumnNum", 
                NumberConverter::ConvertInt32ToWString(in_columnTag));
        }
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULTablesMetadataSource::Move(DSIDirection in_direction, simba_signed_native in_offset)
{
    if (DSI_DIR_NEXT != in_direction)
    {
        ULTHROWGEN(L"MDResultSetTraverseDirNotSupported");
    }

	if (!m_hasStartedFetch)
	{
		m_hasStartedFetch = true;
		m_rowItr = m_Tables.begin();
	}
	else
	{
		++m_rowItr;
	}

	return (m_rowItr < m_Tables.end());
}
// Private =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULTablesMetadataSource::InitializeData(boost::shared_ptr<MapDClient>client, TSessionId sessionId, 
	simba_wstring catalog, simba_wstring schema)
{
	//	m_Tables.reserve(25);
	SQLTablesInfo tableInfo;

	std::vector<std::string> thrift_tables;
	client->get_tables(thrift_tables, sessionId);
//	TTableDetails thrift_table_details;

	for (const auto& table_name : thrift_tables)
	{
//		client->get_table_details(thrift_table_details, sessionId, table_name);
		tableInfo.Reset();
		tableInfo.m_catalog = catalog;
		tableInfo.m_schema = schema;
		tableInfo.m_tableName = simba_wstring(table_name);
		tableInfo.m_remarks = "";
		tableInfo.m_tableType = L"TABLE";
		m_Tables.push_back(tableInfo);
	}
}
