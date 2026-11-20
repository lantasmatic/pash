/**
 * @file Command.h
 * @brief The command interfaces implemented by plugins (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Export.h"

#include <CLI/CLI.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pash::sdk
{

class Context;

/**
 * @brief Static description of a command.
 */
struct CommandInfo
{
    std::string name;                 ///< What the user types, e.g. "ls".
    std::string summary;              ///< One line for `help`.
    std::string category;             ///< Group heading in `help`, e.g. "Navigation".
    std::vector<std::string> aliases; ///< Alternative names, e.g. {"l"}.
    Access access = Access::None;     ///< Minimum access level.
    std::uint32_t flags = CommandFlag::None;
};

/**
 * @brief One use of a command: one dispatch, one help render or one completion request.
 * @details The host creates a fresh Invocation and a fresh CLI::App every time, so options bound to members never carry
 * values over from an earlier REPL line (ARCHITECTURE.md §9.9).
 */
class PASH_SDK_API Invocation
{
public:
    virtual ~Invocation();

    /**
     * @brief Declare options and positionals on a fresh, host-owned App. Bind them to members of this object.
     */
    virtual void Define(CLI::App& app) = 0;

    /**
     * @brief The access level needed for the parsed arguments.
     * @details Called after a successful parse. The host uses the maximum of this and CommandInfo::access, so the
     * default (Access::None) means "what the command declared".
     */
    virtual Access Required() const;

    /**
     * @brief Run the command.
     * @param ctx Grants exactly the access the host resolved for this invocation.
     * @throws sdk::Error, core::Error To report a failure to the user.
     */
    virtual ExitCode Run(Context& ctx) = 0;
};

/**
 * @brief A command. Owned by the plugin that registers it, and alive until the plugin shuts down.
 */
class PASH_SDK_API Command
{
public:
    virtual ~Command();

    virtual const CommandInfo& Info() const = 0;

    virtual std::unique_ptr<Invocation> NewInvocation() const = 0;
};

} // namespace pash::sdk
