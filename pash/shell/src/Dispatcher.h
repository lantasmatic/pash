/**
 * @file Dispatcher.h
 * @brief Runs one command line through the pipeline of ARCHITECTURE.md §5.3.
 */

#pragma once

#include "CommandRegistry.h"

#include <pash/console/Console.h>
#include <pash/sdk/Command.h>
#include <pash/sdk/ExitCode.h>

#include <string>
#include <string_view>
#include <vector>

namespace pash::shell
{

class Shell;

class Dispatcher
{
public:
    Dispatcher(Shell& shell, const CommandRegistry& registry, console::Console& console) noexcept;

    /**
     * @brief Resolve, parse and run one command.
     * @param args The command name followed by its arguments.
     * @return The exit code. Every exception from plugin code is caught and reported here (§9.6).
     */
    sdk::ExitCode Dispatch(const std::vector<std::string>& args);

    /**
     * @brief Apply the host's conventions to the fresh App of a command. Used for dispatch and for `help CMD`.
     */
    static void ConfigureApp(CLI::App& app, const sdk::CommandInfo& info);

    /**
     * @brief Print "pash: <command>: <message>" and an optional "hint: <hint>" to the error stream.
     */
    void Report(std::string_view command, std::string_view message, std::string_view hint = {}) const;

private:
    sdk::ExitCode Run(const RegisteredCommand& entry, const std::vector<std::string>& args);

    Shell& _shell;
    const CommandRegistry& _registry;
    console::Console& _console;
};

} // namespace pash::shell
