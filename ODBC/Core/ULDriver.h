// =================================================================================================
///  @file ULDriver.h
///
///  UltraLight DSIDriver implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULDRIVER_H_
#define _SIMBA_ULTRALIGHT_ULDRIVER_H_

#include "UltraLight.h"

#include "DSIDriver.h"
#include "DSIFileLogger.h"

namespace Simba
{
namespace UltraLight
{
    /// @brief UltraLight DSIDriver implementation class.
    class ULDriver : public Simba::DSI::DSIDriver
    {
    // Public ======================================================================================
    public:
        /// @brief Constructor.
        ULDriver();

        /// @brief Destructor.
        virtual ~ULDriver();

        /// @brief Factory method for creating IEnvironments.
        ///
        /// @return The newly created IEnvironment. (OWN)
        virtual Simba::DSI::IEnvironment* CreateEnvironment();

        /// @brief Gets the driver-wide logging interface.
        ///
        /// @return The driver-wide logging interface. (NOT OWN)
        virtual Simba::Support::ILogger* GetDriverLog();

    // Private =====================================================================================
    private:
        /// @brief Overrides some of the default driver properties as defined in 
        /// DSIDriverProperties.h.
        void SetDriverPropertyValues();

        // Driver-wide ILogger.
        Simba::DSI::DSIFileLogger m_driverlog;
    };
}
}

#endif
