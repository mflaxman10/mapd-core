// =================================================================================================
///  @file ULStatement.cpp
///
///  UltraLight DSIStatement implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULStatement.h"
#include "IConnection.h"
#include "ULConnection.h"
#include "ULDataEngine.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULStatement::ULStatement(IConnection* in_connection) : DSIStatement(in_connection) {
  ENTRANCE_LOG(GetLog(), "OmniSci::ODBCDriver", "ULStatement", "ULStatement");

  // Default statement properties are set by the DSIStatement parent class, however they
  // can be overridden here. See DSIStmtProperties.h for more information on default
  // properties. Additionally, custom statement properties can be added, see
  // GetCustomProperty(), GetCustomPropertyType(), IsCustomProperty(), and
  // SetCustomProperty() on DSIStatement.

  ULConnection* conn = (ULConnection*)in_connection;

  SetProperty(DSI_STMT_MAX_ROWS,
              AttributeData::MakeNewUIntNativeAttributeData(
                  conn->m_maxRows > 0 ? conn->m_maxRows : 0));
  /*	SetProperty(DSI_STMT_ROWSET_SIZE,
                  AttributeData::MakeNewUIntNativeAttributeData(0));
          SetProperty(DSI_STMT_RETRIEVE_DATA,
                  AttributeData::MakeNewUIntNativeAttributeData(DSI_RD_OFF));
                  */
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULStatement::~ULStatement() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IDataEngine* ULStatement::CreateDataEngine() {
  ENTRANCE_LOG(GetLog(), "OmniSci::ODBCDriver", "ULStatement", "CreateDataEngine");
  return new ULDataEngine(this);
}
