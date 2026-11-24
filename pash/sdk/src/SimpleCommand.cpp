#include "pash/sdk/SimpleCommand.h"

#include <stdexcept>
#include <utility>

namespace pash::sdk
{

SimpleCommand::SimpleCommand(CommandInfo info, DefineFn define, RunFn run, RequiredFn required, FlagsFn flags)
    : _info(std::move(info)), _define(define), _run(run), _required(required), _flags(flags)
{
    if (!_run)
    {
        throw std::invalid_argument("SimpleCommand '" + _info.name + "' needs a run function");
    }
}

SimpleCommand::~SimpleCommand() = default;

const CommandInfo& SimpleCommand::Info() const
{
    return _info;
}

void SimpleCommand::Define(ArgSpec& spec) const
{
    if (_define)
    {
        _define(spec);
    }
}

Access SimpleCommand::Required(const Arguments& args) const
{
    return _required ? _required(args) : Access::None;
}

std::uint32_t SimpleCommand::Flags(const Arguments& args) const
{
    return _flags ? _flags(args) : CommandFlag::None;
}

ExitCode SimpleCommand::Run(Context& ctx, const Arguments& args) const
{
    return _run(ctx, args);
}

} // namespace pash::sdk
