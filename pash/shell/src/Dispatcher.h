/**
 * @file Dispatcher.h
 * @brief Runs one command line through the pipeline of ARCHITECTURE.md §5.3.
 */

#pragma once

#include "CommandRegistry.h"
#include "DispatchMode.h"
#include "ServicesImpl.h"
#include "SessionImpl.h"

#include <pash/console/ConsoleIO.h>
#include <pash/sdk/ExitCode.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

class Shell;

/**
 * @brief Resolves, parses and runs commands, with locks, unlocking and transactions.
 */
class Dispatcher
{
public:
    /**
     * @param registry The commands to resolve against.
     * @param console The terminal to report on.
     * @param session The session, for locks, unlocking and the vault.
     * @param services The host services.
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
     * @param mode How the command line arrived (REPL or one-shot).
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
    /**
     * @brief Run() inside the boundary of §9.6: everything a command throws becomes a message and an exit code.
     */
    sdk::ExitCode Invoke(const RegisteredCommand& command, const std::vector<std::string>& args, DispatchMode mode);

    sdk::ExitCode Run(const RegisteredCommand& entry, const std::vector<std::string>& args, DispatchMode mode);

    const CommandRegistry& _registry;
    console::Console& _console;
    SessionImpl& _session;
    ServicesImpl& _services;
    Shell* _shell;
    bool _assumeYes = false;
};

} // namespace pash::shell
