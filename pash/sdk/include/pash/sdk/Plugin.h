/**
 * @file Plugin.h
 * @brief The plugin base class and the macro that exports it (ARCHITECTURE.md §9.2).
 */

#pragma once

#include "pash/sdk/Command.h"
#include "pash/sdk/Export.h"
#include "pash/sdk/Handshake.h"

#include <cloader/Loadable.h>

#include <string>

namespace pash::sdk
{

/**
 * @brief Static description of a plugin, shown by `pash plugins`.
 * @ingroup sdk_api
 */
struct PluginInfo
{
    std::string name;        ///< Plugin identifier, also the prefix for its settings.
    std::string version;     ///< Display version. Compatibility is checked separately by PashHandshake.
    std::string description; ///< Short explanation of the plugin's purpose.
};

/**
 * @brief Receives the commands of a plugin during Plugin::Register.
 * @ingroup sdk_api
 */
class PASH_SDK_API Registrar
{
public:
    virtual ~Registrar();

    /**
     * @brief Register a command. Non-owning: the plugin owns its commands and keeps them alive until Shutdown().
     */
    virtual void Add(const Command& command) = 0;
};

/**
 * @brief Base class of every plugin.
 * @details Export a plugin with PASH_EXPORT_PLUGIN. Plugins are loaded once at startup and never unloaded while pash
 * runs. A plugin must not have non-trivial globals or static registrars: they would run during dlopen, before the
 * handshake can reject the plugin (ARCHITECTURE.md §9.5).
 * @ingroup sdk_api
 */
class PASH_SDK_API Plugin : public cloader::Loadable
{
public:
    ~Plugin() override; // key function: one vtable and typeinfo per process, in pash-sdk

    /// @brief Return metadata by value. Use the same plugin name for each call.
    virtual PluginInfo Info() const = 0;

    /**
     * @brief Offer the plugin's commands to the host during startup.
     * @param registrar Borrowed only for this call. Pass persistent command objects to Registrar::Add().
     * @warning A thrown exception rejects this registration. Avoid side effects in startup code.
     * @see Command::Define(), Shutdown()
     */
    virtual void Register(Registrar& registrar) = 0;

    /**
     * @brief Called before the plugin is destroyed and unloaded. Stop anything the plugin started.
     */
    virtual void Shutdown() noexcept;
};

} // namespace pash::sdk

/**
 * @ingroup sdk_api
 * @brief Export a plugin class from the current shared library.
 * @details Defines cloader's factory and delete functions for the fixed class name PashPlugin. The factory runs the
 * version handshake inside the plugin and refuses (returns null) on a mismatch, before any C++ object is exchanged.
 * Use it exactly once per plugin, at namespace scope.
 * @param PluginClass A default-constructible subclass of pash::sdk::Plugin.
 */
#define PASH_EXPORT_PLUGIN(PluginClass)                                                                                \
    DECLARE_CLOADER_NEW_INSTANCE(PashPlugin)                                                                           \
    {                                                                                                                  \
        auto* pashHandshake = static_cast<::pash::sdk::PashHandshake*>(args);                                          \
        if (!::pash::sdk::detail::Accept(pashHandshake))                                                               \
        {                                                                                                              \
            return nullptr;                                                                                            \
        }                                                                                                              \
        ::pash::sdk::Plugin* pashPlugin = new PluginClass();                                                           \
        pashHandshake->outPlugin = pashPlugin;                                                                         \
        return pashPlugin;                                                                                             \
    }                                                                                                                  \
    DECLARE_CLOADER_DELETE_INSTANCE(PashPlugin)                                                                        \
    {                                                                                                                  \
        delete instance;                                                                                               \
    }
