#include "CommandRegistry.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace pash::shell
{

namespace
{

bool IsValidName(std::string_view name)
{
    if (name.empty() || name.front() == '-')
    {
        return false;
    }
    return std::none_of(name.begin(), name.end(), [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '$' || c == '"' || c == '\'';
    });
}

std::size_t EditDistance(std::string_view a, std::string_view b)
{
    std::vector<std::size_t> previous(b.size() + 1);
    std::vector<std::size_t> current(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j)
    {
        previous[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i)
    {
        current[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j)
        {
            const std::size_t substitution = previous[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            current[j] = std::min({ previous[j] + 1, current[j - 1] + 1, substitution });
        }
        std::swap(previous, current);
    }
    return previous[b.size()];
}

} // namespace

CommandRegistry::AddResult CommandRegistry::Add(const sdk::Command& command, std::string plugin, std::size_t owner,
                                                bool builtin)
{
    const sdk::CommandInfo& info = command.Info();
    AddResult result;

    if (!IsValidName(info.name))
    {
        result.error = "invalid command name '" + info.name + "'";
        return result;
    }
    if (auto it = _names.find(info.name); it != _names.end())
    {
        result.error = "command '" + info.name + "' is already registered by '" + it->second->plugin + "'";
        return result;
    }

    // The spec is declared once, here, and kept by the host: parsing, help and completion never call plugin code. An
    // invalid spec rejects the command like an invalid name does. The message is copied inside the catch (§9.6).
    sdk::ArgSpec spec;
    try
    {
        command.Define(spec);
        spec.Validate();
    }
    catch (const std::exception& e)
    {
        result.error = "command '" + info.name + "' has an invalid argument spec: " + e.what();
        return result;
    }
    // A plugin's settings are named after it, so two plugins never read each other's.
    for (const sdk::SettingDef& setting : spec.Settings())
    {
        if (!setting.key.starts_with(plugin + "."))
        {
            result.error = "command '" + info.name + "' declares the setting '" + setting.key +
                           "', which does not start with its plugin's name '" + plugin + ".'";
            return result;
        }
    }

    auto entry = std::make_unique<RegisteredCommand>();
    entry->command = &command;
    entry->spec = std::move(spec);
    entry->name = info.name;
    entry->plugin = std::move(plugin);
    entry->owner = owner;
    entry->access = info.access;
    entry->flags = info.flags;
    entry->builtin = builtin;
    entry->hidden = (info.flags & sdk::CommandFlag::Hidden) != 0;

    _names.emplace(entry->name, entry.get());
    for (const std::string& alias : info.aliases)
    {
        if (!IsValidName(alias) || _names.contains(alias))
        {
            result.skippedAliases.push_back(alias);
            continue;
        }
        entry->aliases.push_back(alias);
        _names.emplace(alias, entry.get());
    }

    _commands.push_back(std::move(entry));
    result.added = true;
    return result;
}

void CommandRegistry::RemoveOwner(std::size_t owner)
{
    std::erase_if(_commands,
                  [owner](const std::unique_ptr<RegisteredCommand>& entry) { return entry->owner == owner; });
    Reindex();
}

void CommandRegistry::Reindex()
{
    // Rebuild the name index from the remaining commands, keeping first-come precedence.
    _names.clear();
    for (const auto& entry : _commands)
    {
        _names.emplace(entry->name, entry.get());
    }
    for (const auto& entry : _commands)
    {
        for (const std::string& alias : entry->aliases)
        {
            _names.emplace(alias, entry.get());
        }
    }
}

const RegisteredCommand* CommandRegistry::Find(std::string_view nameOrAlias) const
{
    auto it = _names.find(nameOrAlias);
    return it == _names.end() ? nullptr : it->second;
}

std::vector<const RegisteredCommand*> CommandRegistry::Commands() const
{
    std::vector<const RegisteredCommand*> commands;
    commands.reserve(_commands.size());
    for (const auto& entry : _commands)
    {
        commands.push_back(entry.get());
    }
    return commands;
}

std::optional<std::string> CommandRegistry::Suggest(std::string_view unknown) const
{
    std::optional<std::string> best;
    std::size_t bestDistance = 0;
    for (const auto& [name, entry] : _names)
    {
        if (entry->hidden)
        {
            continue;
        }
        const std::size_t distance = EditDistance(unknown, name);
        // Close enough to be a typo, and not a suggestion that shares almost nothing with the input.
        if (distance <= 2 && distance < name.size() && (!best || distance < bestDistance))
        {
            best = name;
            bestDistance = distance;
        }
    }
    return best;
}

void CommandRegistry::Clear() noexcept
{
    _names.clear();
    _commands.clear();
}

} // namespace pash::shell
