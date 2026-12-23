/**
 * @file PluginManager.h
 * @brief Discovers, checks, loads and shuts down plugins (ARCHITECTURE.md §9.5, §9.7).
 */

#pragma once

#include "CommandRegistry.h"

#include <pash/sdk/Plugin.h>

#include <cloader/ClassLoader.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

enum class PluginStatus
{
    Loaded,    ///< Registered its commands.
    Rejected,  ///< Refused by the handshake (version or ABI mismatch).
    Failed,    ///< Could not be loaded, instantiated or registered.
    Untrusted, ///< Failed the trust check and was never opened.
    Disabled,  ///< Listed in `disabled-plugins` in .pash.conf, and never opened.
};

std::string_view ToString(PluginStatus status) noexcept;

/**
 * @brief What happened to one plugin candidate. Every string here is host-owned.
 */
struct PluginRecord
{
    std::string name; ///< Plugin::Info().name, or the file stem if it never got that far.
    std::string version;
    std::string description;
    std::filesystem::path path; ///< Empty for the built-ins.
    PluginStatus status = PluginStatus::Failed;
    std::string reason;                ///< Why it is not loaded.
    std::vector<std::string> warnings; ///< Problems that did not stop it, such as skipped aliases.
    bool builtin = false;

    /**
     * @brief Whether this record is a problem worth a warning: anything not loaded, except plugins the user disabled.
     */
    bool Failed() const noexcept
    {
        return status != PluginStatus::Loaded && status != PluginStatus::Disabled;
    }
};

class PluginManager
{
public:
    PluginManager() = default;
    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;
    ~PluginManager();

    /**
     * @brief Load the shell's own commands through the same path as external plugins.
     * @param registry Where the command registers itself.
     * @param factory A factory with the PASH_EXPORT_PLUGIN contract.
     */
    void LoadBuiltin(cloader::NewInstanceFn factory, CommandRegistry& registry);

    /**
     * @brief Load every plugin file in a directory, in sorted order.
     * @param directory The directory to scan for plugin files.
     * @param registry Where each plugin registers its commands.
     * @param disabled File stems (plugin names) to skip without opening them.
     * @return False if the directory does not exist.
     */
    bool LoadDirectory(const std::filesystem::path& directory, CommandRegistry& registry,
                       const std::set<std::string, std::less<>>& disabled = {});

    const std::vector<PluginRecord>& Records() const noexcept;

    /**
     * @brief Shut down and unload every plugin: Plugin::Shutdown(), then destroy the instances, then unload the
     * libraries in reverse load order. The registry must already be cleared.
     */
    void Shutdown() noexcept;

private:
    using Loader = cloader::ClassLoader<cloader::Loadable>;

    struct LoadedPlugin
    {
        // Members are destroyed bottom-up: the instance goes before the library that holds its code.
        std::unique_ptr<Loader> loader;
        cloader::LoadablePtr<cloader::Loadable> instance;
        sdk::Plugin* plugin = nullptr; ///< Same object as instance, typed through the handshake (§9.4).
    };

    void LoadFile(const std::filesystem::path& file, const std::filesystem::path& root, CommandRegistry& registry,
                  const std::set<std::string, std::less<>>& disabled);
    void Load(std::unique_ptr<Loader> loader, PluginRecord record, CommandRegistry& registry);

    std::vector<LoadedPlugin> _plugins;
    std::vector<PluginRecord> _records;
    std::vector<std::filesystem::path> _seen; ///< Canonical paths already considered, for de-duplication.
    std::size_t _nextOwner = 0;
};

} // namespace pash::shell
