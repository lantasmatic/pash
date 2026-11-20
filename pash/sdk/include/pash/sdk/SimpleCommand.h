/**
 * @file SimpleCommand.h
 * @brief A Command whose per-invocation state is a plain struct.
 */

#pragma once

#include "pash/sdk/Command.h"

#include <memory>
#include <utility>

namespace pash::sdk
{

/**
 * @brief Implements Command and Invocation from three plain functions.
 * @details Each invocation gets a value-initialised Args. Define binds options into it, Execute receives it after
 * parsing, and the optional Required raises the access level depending on the parsed arguments.
 * @code{.cpp}
 * struct EchoArgs { std::vector<std::string> words; };
 *
 * sdk::SimpleCommand<EchoArgs> echo(
 *     { .name = "echo", .summary = "Print the arguments", .category = "Tools" },
 *     [](CLI::App& app, EchoArgs& args) { app.add_option("words", args.words); },
 *     [](sdk::Context& ctx, const EchoArgs& args) { ...; return sdk::ExitCode::Ok; });
 * @endcode
 * @tparam Args The per-invocation state. Must be default-constructible.
 */
template <class Args>
class SimpleCommand : public Command
{
public:
    using DefineFn = void (*)(CLI::App& app, Args& args);
    using ExecuteFn = ExitCode (*)(Context& ctx, const Args& args);
    using RequiredFn = Access (*)(const Args& args);

    SimpleCommand(CommandInfo info, DefineFn define, ExecuteFn execute, RequiredFn required = nullptr)
        : _info(std::move(info)), _define(define), _execute(execute), _required(required)
    {
    }

    const CommandInfo& Info() const override
    {
        return _info;
    }

    std::unique_ptr<Invocation> NewInvocation() const override
    {
        return std::make_unique<SimpleInvocation>(*this);
    }

private:
    class SimpleInvocation final : public Invocation
    {
    public:
        explicit SimpleInvocation(const SimpleCommand& command) : _command(command)
        {
        }

        void Define(CLI::App& app) override
        {
            if (_command._define)
            {
                _command._define(app, _args);
            }
        }

        Access Required() const override
        {
            return _command._required ? _command._required(_args) : Access::None;
        }

        ExitCode Run(Context& ctx) override
        {
            return _command._execute(ctx, _args);
        }

    private:
        const SimpleCommand& _command;
        Args _args{};
    };

    CommandInfo _info;
    DefineFn _define;
    ExecuteFn _execute;
    RequiredFn _required;
};

} // namespace pash::sdk
