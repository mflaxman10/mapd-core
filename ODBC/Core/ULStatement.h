// =================================================================================================
///  @file ULStatement.h
///
///  UltraLight DSIStatement implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULSTATEMENT_H_
#define _SIMBA_ULTRALIGHT_ULSTATEMENT_H_

#include "UltraLight.h"
#include "DSIStatement.h"

namespace Simba
{
namespace UltraLight
{
    /// @brief UltraLight DSIStatement implementation class.
    class ULStatement : public Simba::DSI::DSIStatement
    {
    // Public ======================================================================================
    public:
        /// @brief Constructor.
        /// 
        /// Default property values and limits can be overridden here.
        /// 
        /// @param in_connection            The parent connection (NOT OWN).
        ULStatement(Simba::DSI::IConnection* in_connection);

        /// @brief Destructor.
        ~ULStatement();

        /// @brief Constructs a new data engine instance.
        ///
        /// @return A new IDataEngine instance. (OWN)
        virtual Simba::DSI::IDataEngine* CreateDataEngine();
    };
}
}

#endif
