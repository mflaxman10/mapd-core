// =================================================================================================
///  @file ULEnvironment.h
///
///  UltraLight DSIEnvironment implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULENVIRONMENT_H_
#define _SIMBA_ULTRALIGHT_ULENVIRONMENT_H_

#include "UltraLight.h"
#include "DSIEnvironment.h"

namespace Simba
{
namespace UltraLight
{
    /// @brief UltraLight DSIEnvironment implementation class.
    class ULEnvironment : public Simba::DSI::DSIEnvironment
    {
    // Public ======================================================================================
    public:
        /// @brief Constructor.
        ///
        /// @param in_driver        The IDriver associated with this environment instance. (NOT OWN)
        ULEnvironment(Simba::DSI::IDriver* in_driver);

        /// @brief Destructor.
        ~ULEnvironment();

        /// @brief Creates and returns a new IConnection instance.
        ///
        /// @return New IConnection instance. (OWN)
        Simba::DSI::IConnection* CreateConnection();
    };
}
}

#endif
