/**
 * @file Dispatcher.h
 * @brief Runs one command line through the pipeline of ARCHITECTURE.md §5.3.
 */

#pragma once

#include "CommandRegistry.h"
#include "ServicesImpl.h"
#include "SessionImpl.h"

#include <pash/console/Console.h>
#include <pash/sdk/ExitCode.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

class Shell;

/**
 * @brief How a command line reaches the dispatcher.
 */
struct DispatchMode
{
    enum class Kind : std::uint8_t
    {
        OneShot, ///< `pash CMD ARGS...`: the session is locked (key and vault wiped) when the command ends.
        Repl,    ///< A line of the interactive shell.
        Nested,  ///< A line of a nested shell (`edit`): only commands with every `filter` flag are offered.
    };

    Kind kind = Kind::OneShot;
    std::uint32_t filter = 0;

    bool Interactive() const noexcept
    {
        return kind != Kind::OneShot;
    }

    static DispatchMode OneShot() noexcept
    {
        return { Kind::OneShot, 0 };
    }

    static DispatchMode Repl() noexcept
    {
        return { Kind::Repl, 0 };
    }

    static DispatchMode Nested(std::uint32_t filter) noexcept
    {
        return { Kind::Nested, filter };
    }
};

/**
 * @brief Resolves, parses and runs commands, with locks, unlocking and transactions.
 */
class Dispatcher
{
public:
    /**
     * @param shell For the built-ins; null in tests that only run plugin-style commands.
     */
    Dispatcher(const CommandRegistry& registry, console::Console& console, SessionImpl& session, ServicesImpl& services,
               Shell* shell = nullptr) noexcept;

    /**
     * @brief `--yes`: answer yes to every confirmation.
     */
    void SetAssumeYes(bool yes) noexcept;

    bool AssumeYes() const noexcept;

    /**
     * @brief Resolve, parse and run one command.
     * @param args The command name followed by its arguments.
     * @return The exit code. Every exception from plugin code is caught and reported here (§9.6).
     */
    sdk::ExitCode Dispatch(const std::vector<std::string>& args, DispatchMode mode = DispatchMode::OneShot());

    /**
     * @brief Whether a command is offered in a mode: the nested filter, and REPL-only commands outside the REPL.
     */
    static bool Offered(const RegisteredCommand& entry, DispatchMode mode);

    /**
     * @brief Print "pash: <command>: <message>" and an optional "hint: <hint>" to the error stream.
     */
    void Report(std::string_view command, std::string_view message, std::string_view hint = {}) const;

    /**
     * @brief Print "pash: <command>: warning: <message>".
     */
    void Warn(std::string_view command, std::string_view message) const;

private:
    sdk::ExitCode Run(const RegisteredCommand& entry, const std::vector<std::string>& args, DispatchMode mode);

    const CommandRegistry& _registry;
    console::Console& _console;
    SessionImpl& _session;
    ServicesImpl& _services;
    Shell* _shell;
    bool _assumeYes = false;
};

} // namespace pash::shell
