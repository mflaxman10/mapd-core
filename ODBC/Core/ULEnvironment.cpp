// =================================================================================================
///  @file ULEnvironment.cpp
///
///  UltraLight DSIEnvironment implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULEnvironment.h"

#include "IDriver.h"
#include "ULConnection.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

// Public ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULEnvironment::ULEnvironment(IDriver* in_driver) : DSIEnvironment(in_driver)
{
    ENTRANCE_LOG(GetLog(), "MapD::MapDDriver", "ULEnvironment", "ULEnvironment");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULEnvironment::~ULEnvironment()
{
    ; // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IConnection* ULEnvironment::CreateConnection()
{
    ENTRANCE_LOG(GetLog(), "MapD::MapDDriver", "ULEnvironment", "CreateConnection");
    return new ULConnection(this);
}
