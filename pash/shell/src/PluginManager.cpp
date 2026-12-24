#include "PluginManager.h"

#include "BuildConfig.h"
#include "platform/Platform.h"

#include <cloader/Exception.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <string>
#include <system_error>
#include <utility>

namespace pash::shell
{

namespace
{

class RegistrarImpl final : public sdk::Registrar
{
public:
    RegistrarImpl(CommandRegistry& registry, PluginRecord& record, std::size_t owner)
        : _registry(registry), _record(record), _owner(owner)
    {
    }

    void Add(const sdk::Command& command) override
    {
        CommandRegistry::AddResult result = _registry.Add(command, _record.name, _owner, _record.builtin);
        if (!result.added)
        {
            _record.warnings.push_back(result.error);
        }
        for (const std::string& alias : result.skippedAliases)
        {
            _record.warnings.push_back("alias '" + alias + "' of '" + command.Info().name + "' is already taken");
        }
    }

private:
    CommandRegistry& _registry;
    PluginRecord& _record;
    std::size_t _owner;
};

std::string Version(std::uint32_t major, std::uint32_t minor)
{
    return std::to_string(major) + "." + std::to_string(minor);
}

/**
 * @brief Describe a refused handshake. Copies every string out of the plugin's memory.
 */
std::string DescribeRejection(const sdk::PashHandshake& handshake)
{
    std::string text = handshake.outError ? handshake.outError : "refused by the plugin";
    if (handshake.outAbiTag)
    {
        text += " (plugin: SDK " + Version(handshake.outApiMajor, handshake.outApiMinor) + ", " + handshake.outAbiTag;
        text += "; host: SDK " + Version(handshake.apiMajor, handshake.apiMinor) + ", " + handshake.abiTag + ")";
    }
    return text;
}

} // namespace

std::string_view ToString(PluginStatus status) noexcept
{
    switch (status)
    {
    case PluginStatus::Loaded:
        return "loaded";
    case PluginStatus::Rejected:
        return "rejected";
    case PluginStatus::Failed:
        return "failed";
    case PluginStatus::Untrusted:
        return "untrusted";
    case PluginStatus::Disabled:
        return "disabled";
    }
    return "unknown";
}

PluginManager::~PluginManager()
{
    Shutdown();
}

void PluginManager::LoadBuiltin(cloader::NewInstanceFn factory, CommandRegistry& registry)
{
    PluginRecord record;
    record.name = "builtins";
    record.builtin = true;
    Load(std::make_unique<Loader>(factory), std::move(record), registry);
}

bool PluginManager::LoadDirectory(const std::filesystem::path& directory, CommandRegistry& registry,
                                  const std::set<std::string, std::less<>>& disabled)
{
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error))
    {
        return false;
    }
    const std::filesystem::path root = std::filesystem::canonical(directory, error);
    if (error)
    {
        return false;
    }

    std::vector<std::filesystem::path> candidates;
    for (const auto& entry : std::filesystem::directory_iterator(root, error))
    {
        if (entry.path().extension() == PASH_PLUGIN_SUFFIX)
        {
            candidates.push_back(entry.path());
        }
    }
    std::sort(candidates.begin(), candidates.end());

    for (const std::filesystem::path& candidate : candidates)
    {
        LoadFile(candidate, root, registry, disabled);
    }
    return true;
}

void PluginManager::LoadFile(const std::filesystem::path& file, const std::filesystem::path& root,
                             CommandRegistry& registry, const std::set<std::string, std::less<>>& disabled)
{
    PluginRecord record;
    record.name = file.stem().string();
    record.path = file;

    if (disabled.contains(record.name))
    {
        record.status = PluginStatus::Disabled;
        record.reason = "disabled by configuration";
        _records.push_back(std::move(record));
        return;
    }

    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::canonical(file, error);
    if (error)
    {
        record.reason = "cannot resolve the path: " + error.message();
        _records.push_back(std::move(record));
        return;
    }
    for (const std::filesystem::path& seen : _seen)
    {
        if (std::filesystem::equivalent(seen, canonical, error))
        {
            return; // the same file reached twice, e.g. via --plugin-dir and the bundled directory
        }
    }
    _seen.push_back(canonical);
    record.path = canonical;

    platform::TrustVerdict verdict = platform::CheckPluginTrust(canonical, root);
    if (!verdict.trusted)
    {
        record.status = PluginStatus::Untrusted;
        record.reason = std::move(verdict.reason);
        _records.push_back(std::move(record));
        return;
    }

    std::unique_ptr<Loader> loader;
    try
    {
        loader = std::make_unique<Loader>(canonical.string().c_str(), PASH_PLUGIN_CLASS_NAME);
    }
    catch (const cloader::SymbolNotFoundException&)
    {
        record.reason = "not a pash plugin (no " PASH_PLUGIN_CLASS_NAME " entry point)";
    }
    catch (const cloader::FileNotFoundException&)
    {
        // cloader maps every dlopen/LoadLibrary failure to this; the loader's own message needs CLOADER_LOG.
        record.reason = "the dynamic loader could not open it (run with -vv to see why)";
    }
    catch (const std::exception& e)
    {
        record.reason = e.what();
    }
    if (!loader)
    {
        _records.push_back(std::move(record));
        return;
    }

    Load(std::move(loader), std::move(record), registry);
}

void PluginManager::Load(std::unique_ptr<Loader> loader, PluginRecord record, CommandRegistry& registry)
{
    LoadedPlugin entry;
    // The loader lives in `entry`, outside every try block below: an InstantiationException may hold an
    // exception_ptr into the plugin's code, so the library must outlive it (ARCHITECTURE.md §9.5).
    entry.loader = std::move(loader);

    sdk::PashHandshake handshake = sdk::detail::MakeHostHandshake();
    bool instantiated = false;
    try
    {
        entry.instance = entry.loader->NewInstance(&handshake);
        instantiated = true;
    }
    catch (const cloader::InstantiationException& e)
    {
        record.status = handshake.outError ? PluginStatus::Rejected : PluginStatus::Failed;
        record.reason = handshake.outError ? DescribeRejection(handshake) : std::string(e.what());
    }
    catch (const std::exception& e)
    {
        record.reason = e.what();
    }
    if (!instantiated)
    {
        _records.push_back(std::move(record));
        return;
    }

    entry.plugin = handshake.outPlugin;
    if (!entry.plugin)
    {
        record.reason = "the plugin did not report its instance in the handshake";
        _records.push_back(std::move(record));
        return;
    }

    const std::size_t owner = _nextOwner++;
    bool registered = false;
    try
    {
        sdk::PluginInfo info = entry.plugin->Info();
        if (!info.name.empty())
        {
            record.name = std::move(info.name);
        }
        record.version = std::move(info.version);
        record.description = std::move(info.description);

        RegistrarImpl registrar(registry, record, owner);
        entry.plugin->Register(registrar);
        registered = true;
    }
    catch (const std::exception& e)
    {
        record.reason = std::string("failed to register its commands: ") + e.what();
    }
    catch (...)
    {
        record.reason = "failed to register its commands: unknown exception";
    }
    if (!registered)
    {
        registry.RemoveOwner(owner);
        entry.plugin->Shutdown();
        record.status = PluginStatus::Failed;
        _records.push_back(std::move(record));
        return; // `entry` destroys the instance, then unloads the library
    }

    record.status = PluginStatus::Loaded;
    _records.push_back(std::move(record));
    _plugins.push_back(std::move(entry));
}

const std::vector<PluginRecord>& PluginManager::Records() const noexcept
{
    return _records;
}

void PluginManager::Shutdown() noexcept
{
    for (LoadedPlugin& loaded : _plugins)
    {
        loaded.plugin->Shutdown();
    }
    for (auto it = _plugins.rbegin(); it != _plugins.rend(); ++it)
    {
        it->plugin = nullptr;
        it->instance.reset();
    }
    for (auto it = _plugins.rbegin(); it != _plugins.rend(); ++it)
    {
        it->loader.reset();
    }
    _plugins.clear();
}

} // namespace pash::shell
