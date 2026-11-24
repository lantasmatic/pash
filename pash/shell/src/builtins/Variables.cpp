// set and unset: shell variables, expanded as $NAME in later lines (ARCHITECTURE.md §4.7).

#include "ContextImpl.h"
#include "SessionImpl.h"
#include "Tokenizer.h"
#include "builtins/Commands.h"

#include <pash/console/Text.h>
#include <pash/sdk/sdk.h>

#include <ostream>
#include <string>

namespace pash::shell::builtins
{

namespace
{

using sdk::ExitCode;

void CheckName(std::string_view name)
{
    if (!IsVariableName(name))
    {
        throw sdk::Error(ExitCode::Usage, "'" + console::EscapeControls(name) + "' is not a variable name",
                         "names are letters, digits and _, and do not start with a digit");
    }
}

} // namespace

// ---------- set

SetCommand::SetCommand()
    : BuiltinCommand("set", category::Shell, "Set a shell variable, or list them", {}, sdk::Access::None,
                     sdk::CommandFlag::ReplOnly)
{
}

void SetCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("name", "Variable to set or show; nothing lists them all").Placeholder("NAME");
    spec.Positional("value", "Its value, used as $NAME in later lines. Kept in memory until the shell ends, and never "
                             "given to other programs")
        .Placeholder("VALUE");
}

ExitCode SetCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    SessionImpl& session = ContextImpl::From(ctx).GetSessionImpl();
    std::ostream& out = ctx.GetConsole().Out();
    const auto name = args.Get("name");
    if (!name)
    {
        // Quoted so that each line can be typed back as it is.
        for (const auto& [variable, value] : session.Variables())
        {
            out << variable << '=' << console::EscapeControls(QuoteWord(value)) << '\n';
        }
        return ExitCode::Ok;
    }

    CheckName(*name);
    if (const auto value = args.Get("value"))
    {
        session.SetVariable(*name, std::string(*value));
        return ExitCode::Ok;
    }
    const auto value = session.Variable(*name);
    if (!value)
    {
        throw sdk::Error(ExitCode::Error, "no variable $" + std::string(*name));
    }
    out << console::EscapeControls(*value, true) << '\n';
    return ExitCode::Ok;
}

// ---------- unset

UnsetCommand::UnsetCommand()
    : BuiltinCommand("unset", category::Shell, "Forget shell variables", {}, sdk::Access::None,
                     sdk::CommandFlag::ReplOnly)
{
}

void UnsetCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("names", "Variables to forget").Placeholder("NAME").Many().Required();
}

ExitCode UnsetCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    SessionImpl& session = ContextImpl::From(ctx).GetSessionImpl();
    for (const std::string& name : args.All("names"))
    {
        CheckName(name);
    }
    for (const std::string& name : args.All("names"))
    {
        (void)session.UnsetVariable(name); // like a POSIX shell: forgetting what is not set is fine
    }
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
