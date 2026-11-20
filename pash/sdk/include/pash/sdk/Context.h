/**
 * @file Context.h
 * @brief What a running command can reach (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/Export.h"

#include <pash/console/Console.h>

namespace pash::sdk
{

/**
 * @brief Implemented by the shell, one per dispatch. Grants exactly the access the host resolved.
 * @note GetSession(), GetServices(), GetProfile(), GetVault() and EditVault() arrive with the session model in roadmap
 * phase 3. Adding them changes the vtable and bumps the SDK API major version.
 */
class PASH_SDK_API Context
{
public:
    virtual ~Context();

    /**
     * @brief The access level granted to this invocation.
     */
    virtual Access Granted() const = 0;

    /**
     * @brief Output streams for data (Out) and diagnostics (Err).
     */
    virtual console::Console& GetConsole() = 0;
};

} // namespace pash::sdk
