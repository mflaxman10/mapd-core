// =================================================================================================
///  @file Main_Windows.cpp
///
///  Implementation of the DllMain() and DSIDriverFactory() for Windows platforms.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "DSIDriverFactory.h"
#include "SimbaSettingReader.h"
#include "ULDriver.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

simba_handle s_moduleId = 0;

//==================================================================================================
/// @brief DLL entry point.
///
/// @param in_module        Handle of the current module.
/// @param in_reasonForCall DllMain called with parameter telling if DLL is loaded into process or 
///                         thread address space.
/// @param in_reserved      Unused.
///
/// @return TRUE if successful, FALSE otherwise.
//==================================================================================================
BOOL APIENTRY DllMain(HINSTANCE in_module, DWORD in_reasonForCall, LPVOID in_reserved)
{
    // Avoid compiler warnings.
    UNUSED(in_reserved);
	
	switch (in_reasonForCall) 
	{
	case DLL_PROCESS_ATTACH:
		s_moduleId = reinterpret_cast<simba_handle>(in_module);
		break;
	case DLL_THREAD_ATTACH:
	case DLL_THREAD_DETACH:
	case DLL_PROCESS_DETACH:
		break;
	}
	return TRUE;
}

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
    out_instanceID = s_moduleId;

    // Set the branding for this driver. The branding affects where in the registry the driver 
    // values are looked up. For example, if the branding is set to "Simba\UltraLight", then in the
    // registry the values would be looked up at HKLM\SOFTWARE\Simba\UltraLight (or
    // HKLM\SOFTWARE\SOFTWARE\Wow6432Node\Simba\UltraLight if running a 32-bit driver on 64-bit
    // Windows) for a base registry path. If the DSII is compiled as a driver, then it will use
    // \Driver as a suffix, if it's configured as a server then it will use \Server as a suffix.
    // Therefore, a 64-bit driver would use the full path of HKLM\SOFTWARE\Simba\UltraLight\Driver
    // to look up the registry keys such as ErrorMessagesPath.
    SimbaSettingReader::SetConfigurationBranding(DRIVER_WINDOWS_BRANDING);

#if defined(SERVERTARGET) && defined(WIN32)
    // Set the server branding for this data source. This will only be used if the DSII is compiled
    // as a server and then installed as a service.
    SimbaSettingReader::SetServiceName("SimbaUltraLightService");
#endif

    return new ULDriver();
}
