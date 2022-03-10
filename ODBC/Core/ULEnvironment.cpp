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

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULEnvironment::ULEnvironment(IDriver* in_driver) : DSIEnvironment(in_driver) {
  LOCAL_ENTER(GetLog());
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULEnvironment::~ULEnvironment() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IConnection* ULEnvironment::CreateConnection() {
  LOCAL_ENTER(GetLog());
  return new ULConnection(this);
}
