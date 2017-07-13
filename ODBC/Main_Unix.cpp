// =================================================================================================
///  @file Main_Unix.cpp
///
///  Implementation of the DSIDriverFactory() for Unix platforms.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "DSIDriverFactory.h"
#include "ULDriver.h"


#ifdef PLATFORM_IOS
#ifndef USE_RESOURCE_BUNDLE
#define USE_RESOURCE_BUNDLE
#endif
#endif 
#include "SimbaSettingReader.h"

#include <unistd.h>

using namespace Simba::UltraLight;
using namespace Simba::DSI;

//==================================================================================================
/// @brief Creates an instance of IDriver for a driver. 
///
/// The resulting object is made available through DSIDriverSingleton::GetDSIDriver().
///
/// @param out_instanceID   Unique identifier for the IDriver instance.
///
/// @return IDriver instance. (OWN)
//==================================================================================================
IDriver* Simba::DSI::DSIDriverFactory(simba_handle& out_instanceID)
{
    out_instanceID = getpid();
    
#if defined (SERVERTARGET)
    SimbaSettingReader::SetConfigurationBranding(SERVER_LINUX_BRANDING);
#elif defined (PLATFORM_IOS)
    SimbaSettingReader::SetConfigurationBranding(DRIVER_IOS_BRANDING);
#else
    SimbaSettingReader::SetConfigurationBranding(DRIVER_LINUX_BRANDING);
#endif
    
#ifdef USE_RESOURCE_BUNDLE
    SimbaSettingReader::SetResourceBundleName("UltraLightIOSBundle");
#endif

    return new ULDriver();
}
