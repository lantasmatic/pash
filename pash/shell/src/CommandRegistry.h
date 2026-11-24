/**
 * @file CommandRegistry.h
 * @brief Name and alias lookup of every command the shell knows.
 */

#pragma once

#include <pash/sdk/ArgSpec.h>
#include <pash/sdk/Command.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

/**
 * @brief A command known to the shell, and who registered it.
 */
struct RegisteredCommand
{
    const sdk::Command* command = nullptr;  ///< Owned by the plugin.
    sdk::ArgSpec spec;                      ///< Declared by Command::Define() at registration; host-owned plain data.
    std::string name;                       ///< Primary name (a host-owned copy).
    std::vector<std::string> aliases;       ///< Aliases that were accepted (host-owned copies).
    std::string plugin;                     ///< Name of the plugin that registered it.
    std::size_t owner = 0;                  ///< Load id of that plugin, see PluginManager.
    sdk::Access access = sdk::Access::None; ///< CommandInfo::access, copied at registration.
    std::uint32_t flags = 0;                ///< CommandInfo::flags, copied at registration.
    bool builtin = false;
    bool hidden = false; ///< CommandFlag::Hidden.
};

/**
 * @brief Maps names and aliases to commands.
 * @details Built-ins are registered first, so plugins can never shadow them. A command whose name is taken is rejected;
 * an alias that is taken is skipped. All strings are copied, so the registry never points into plugin memory except
 * through the Command pointers, and it is cleared before plugins are unloaded.
 */
class CommandRegistry
{
public:
    struct AddResult
    {
        bool added = false;
        std::string error;                       ///< Why the command was rejected.
        std::vector<std::string> skippedAliases; ///< Aliases that were already taken.
    };

    /**
     * @brief Register a command. Calls Command::Info() and Command::Define(); exceptions other than std::exception
     * from Define() and every exception from Info() propagate to the caller.
     */
    AddResult Add(const sdk::Command& command, std::string plugin, std::size_t owner, bool builtin);

    /**
     * @brief Remove every command registered by one plugin (used when its Register() fails halfway).
     */
    void RemoveOwner(std::size_t owner);

    /**
     * @brief Look up a command by name or alias.
     * @return The command, or null. Valid until the registry changes.
     */
    const RegisteredCommand* Find(std::string_view nameOrAlias) const;

    /**
     * @brief Every command, in registration order.
     */
    std::vector<const RegisteredCommand*> Commands() const;

    /**
     * @brief The closest name or alias to a mistyped command, if one is close enough.
     */
    std::optional<std::string> Suggest(std::string_view unknown) const;

    void Clear() noexcept;

private:
    void Reindex();

    std::vector<std::unique_ptr<RegisteredCommand>> _commands;
    std::map<std::string, const RegisteredCommand*, std::less<>> _names; ///< Names and aliases.
};

} // namespace pash::shell
