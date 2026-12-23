/**
 * @file SimpleCommand.h
 * @brief A Command made of plain functions.
 */

#pragma once

#include "pash/sdk/Command.h"
#include "pash/sdk/Export.h"

#include <cstdint>

namespace pash::sdk
{

/**
 * @brief Implements Command from plain functions.
 * @details `define` declares the arguments (may be null for none), `run` receives them after parsing, the optional
 * `required` raises the access level depending on the parsed arguments, and the optional `flags` adds command flags
 * the same way.
 * @code{.cpp}
 * sdk::SimpleCommand echo(
 *     { .name = "echo", .summary = "Print the arguments", .category = "Tools" },
 *     [](sdk::ArgSpec& spec) { spec.Positional("words", "Words to print").Many(); },
 *     [](sdk::Context& ctx, const sdk::Arguments& args) { ...; return sdk::ExitCode::Ok; });
 * @endcode
 * @ingroup sdk_api
 */
class PASH_SDK_API SimpleCommand final : public Command
{
public:
    using DefineFn = void (*)(ArgSpec& spec);
    using RunFn = ExitCode (*)(Context& ctx, const Arguments& args);
    using RequiredFn = Access (*)(const Arguments& args);
    using FlagsFn = std::uint32_t (*)(const Arguments& args);

    /**
     * @throws std::invalid_argument If `run` is null.
     */
    SimpleCommand(CommandInfo info, DefineFn define, RunFn run, RequiredFn required = nullptr, FlagsFn flags = nullptr);
    ~SimpleCommand() override;

    const CommandInfo& Info() const override;

    void Define(ArgSpec& spec) const override;

    Access Required(const Arguments& args) const override;

    std::uint32_t Flags(const Arguments& args) const override;

    ExitCode Run(Context& ctx, const Arguments& args) const override;

private:
    CommandInfo _info;
    DefineFn _define;
    RunFn _run;
    RequiredFn _required;
    FlagsFn _flags;
};

} // namespace pash::sdk
