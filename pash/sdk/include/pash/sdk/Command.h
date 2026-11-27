/**
 * @file Command.h
 * @brief The command interfaces implemented by plugins (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/ArgSpec.h"
#include "pash/sdk/Arguments.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pash::sdk
{

class Context;

/**
 * @brief The usual headings of `help`, for CommandInfo::category. A command may use any other text; `help` shows
 * these first, in this order, and the others after them, alphabetically.
 */
namespace category
{
inline constexpr std::string_view Navigation = "Navigation"; ///< Moving around and finding: cd, ls, tree, find
inline constexpr std::string_view Entries = "Entries";       ///< Groups and entries: cat, mkdir, mv, rm
inline constexpr std::string_view Secrets = "Secrets";       ///< clip, generate
inline constexpr std::string_view Profiles = "Profiles";     ///< profile, passwd
inline constexpr std::string_view Shell = "Shell";           ///< The shell itself: help, config, set, exit
} // namespace category

/**
 * @brief Static description of a command.
 */
struct CommandInfo
{
    std::string name;                 ///< What the user types, e.g. "ls".
    std::string summary;              ///< One line for `help COMMAND` and `--help`.
    std::string category;             ///< Group heading in `help`, e.g. "Navigation".
    std::vector<std::string> aliases; ///< Alternative names, e.g. {"l"}.
    Access access = Access::None;     ///< Minimum access level.
    std::uint32_t flags = CommandFlag::None;
};

/**
 * @brief A command. Owned by the plugin that registers it, and alive until the plugin shuts down.
 * @details A command is stateless: everything one run needs arrives through the Context and the Arguments, so the same
 * object serves every dispatch, help render and completion request. The host owns the argument parser; plugins only
 * declare their arguments (ARCHITECTURE.md §9.9).
 */
class PASH_SDK_API Command
{
public:
    virtual ~Command();

    virtual const CommandInfo& Info() const = 0;

    /**
     * @brief Declare the arguments. Called once, when the command is registered; the host keeps the spec.
     * @details The default declares no arguments. An invalid spec (ArgSpec::Validate()) gets the command rejected with
     * a warning, the same as an invalid name.
     */
    virtual void Define(ArgSpec& spec) const;

    /**
     * @brief The access level needed for these arguments.
     * @details Called after a successful parse. The host uses the maximum of this and CommandInfo::access, so the
     * default (Access::None) means "what the command declared".
     */
    virtual Access Required(const Arguments& args) const;

    /**
     * @brief Flags needed for these arguments, on top of CommandInfo::flags.
     * @details Called after a successful parse, like Required(). The host uses `Info().flags | Flags(args)`, so a
     * command can, for example, be Destructive only with one option. The default adds none.
     */
    virtual std::uint32_t Flags(const Arguments& args) const;

    /**
     * @brief Run the command.
     * @param ctx Grants exactly the access the host resolved for this run.
     * @param args The parsed and checked arguments.
     * @throws sdk::Error, core::Error To report a failure to the user.
     */
    virtual ExitCode Run(Context& ctx, const Arguments& args) const = 0;
};

} // namespace pash::sdk
