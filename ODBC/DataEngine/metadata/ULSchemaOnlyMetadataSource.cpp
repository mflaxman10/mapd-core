// =================================================================================================
///  @file ULSchemaOnlyMetadataSource.cpp
///
///  Implementation of the class ULSchemaOnlyMetadataSource
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULSchemaOnlyMetadataSource.h"

#include <boost/core/ignore_unused.hpp>
#include "BadColumnException.h"
#include "DSITypeUtilities.h"
#include "SqlData.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULSchemaOnlyMetadataSource::ULSchemaOnlyMetadataSource(
    DSIMetadataRestrictions& in_restrictions,
    simba_wstring schema)
    : DSIMetadataSource(in_restrictions), m_hasStartedFetch(false) {
  m_schema = schema;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULSchemaOnlyMetadataSource::~ULSchemaOnlyMetadataSource() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULSchemaOnlyMetadataSource::CloseCursor() {
  m_hasStartedFetch = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULSchemaOnlyMetadataSource::GetMetadata(DSIOutputMetadataColumnTag in_columnTag,
                                             SqlData* in_data,
                                             simba_signed_native in_offset,
                                             simba_signed_native in_maxSize) {
  switch (in_columnTag) {
    case DSI_SCHEMA_NAME_COLUMN_TAG:
      return DSITypeUtilities::OutputWVarCharStringData(
          &m_schema, in_data, in_offset, in_maxSize);
    case DSI_CATALOG_NAME_COLUMN_TAG:
    case DSI_TABLE_NAME_COLUMN_TAG:
      in_data = NULL;
      return FALSE;

    case DSI_TABLE_TYPE_COLUMN_TAG: {
      simba_wstring tableType = "TABLE";
      return DSITypeUtilities::OutputWVarCharStringData(
          &tableType, in_data, in_offset, in_maxSize);
    }
    case DSI_REMARKS_COLUMN_TAG:
      in_data = NULL;
      return FALSE;

    default: {
      // This shouldn't happen as this will be caught in the ODBC layer, however for
      // safety put an exception here.
      DSITHROWEX1(BadColumnException,
                  L"InvalidColumnNum",
                  NumberConverter::ConvertInt32ToWString(in_columnTag));
    }
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULSchemaOnlyMetadataSource::Move(DSIDirection in_direction,
                                      simba_signed_native in_offset) {
  boost::ignore_unused(in_offset);
  if (DSI_DIR_NEXT != in_direction) {
    ULTHROWGEN(L"MDResultSetTraverseDirNotSupported");
  }

  if (!m_hasStartedFetch) {
    m_hasStartedFetch = true;
    return true;
  }

  return false;
}
