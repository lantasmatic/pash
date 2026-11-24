#include "Dispatcher.h"

#include "ArgParser.h"
#include "ContextImpl.h"

#include <pash/console/Error.h>
#include <pash/console/Style.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <algorithm>
#include <exception>
#include <iterator>
#include <ostream>
#include <string>

namespace pash::shell
{

Dispatcher::Dispatcher(Shell& shell, const CommandRegistry& registry, console::Console& console) noexcept
    : _shell(shell), _registry(registry), _console(console)
{
}

void Dispatcher::Report(std::string_view command, std::string_view message, std::string_view hint) const
{
    std::ostream& err = _console.Err();
    std::string prefix = "pash:";
    if (!command.empty())
    {
        prefix += " ";
        prefix += command;
        prefix += ":";
    }
    err << console::Styled{ prefix, console::styles::Error } << ' ' << message << '\n';
    if (!hint.empty())
    {
        err << console::Styled{ "hint:", console::styles::Hint } << ' ' << hint << '\n';
    }
}

sdk::ExitCode Dispatcher::Dispatch(const std::vector<std::string>& args)
{
    if (args.empty())
    {
        Report({}, "no command given", "run 'pash help' to list commands");
        return sdk::ExitCode::Usage;
    }

    const RegisteredCommand* entry = _registry.Find(args.front());
    if (!entry)
    {
        const auto suggestion = _registry.Suggest(args.front());
        Report(args.front(), "unknown command",
               suggestion ? "did you mean '" + *suggestion + "'?" : "run 'pash help' to list commands");
        return sdk::ExitCode::Usage;
    }

    // Every call into plugin code happens inside Run(), so this is the boundary of §9.6. Messages are copied out
    // (printed) inside the handlers; nothing thrown by a plugin outlives them.
    try
    {
        return Run(*entry, args);
    }
    catch (const sdk::Error& e)
    {
        Report(entry->name, e.what(), e.Hint());
        return e.Code();
    }
    catch (const core::AuthError& e)
    {
        Report(entry->name, e.what());
        return sdk::ExitCode::AuthFailed;
    }
    catch (const core::BusyError& e)
    {
        Report(entry->name, e.what());
        return sdk::ExitCode::Busy;
    }
    catch (const core::Error& e)
    {
        Report(entry->name, e.what());
        return sdk::ExitCode::Error;
    }
    catch (const console::InterruptedError&)
    {
        // The prompt already echoed ^C and ended its line: say nothing more.
        return sdk::ExitCode::Interrupted;
    }
    catch (const console::NoTerminalError& e)
    {
        Report(entry->name, e.what(), "run it from a terminal");
        return sdk::ExitCode::NeedsInteraction;
    }
    catch (const console::Error& e)
    {
        Report(entry->name, e.what());
        return sdk::ExitCode::Error;
    }
    catch (const std::exception& e)
    {
        Report(entry->name, "internal error in plugin '" + entry->plugin + "': " + e.what());
        return sdk::ExitCode::Error;
    }
    catch (...)
    {
        Report(entry->name, "internal error in plugin '" + entry->plugin + "': unknown exception");
        return sdk::ExitCode::Error;
    }
}

sdk::ExitCode Dispatcher::Run(const RegisteredCommand& entry, const std::vector<std::string>& args)
{
    const sdk::CommandInfo& info = entry.command->Info();

    // 2. Flags against the mode. There is no interactive shell yet (roadmap phase 3), so every run is one-shot.
    if (info.flags & sdk::CommandFlag::ReplOnly)
    {
        throw sdk::Error(sdk::ExitCode::Usage, "only available in the interactive shell");
    }
    if ((info.flags & sdk::CommandFlag::Interactive) && !_console.IsInteractive())
    {
        throw sdk::Error(sdk::ExitCode::NeedsInteraction, "needs a terminal");
    }

    // 3. Parse against the spec the command declared at registration. No plugin code runs here. `--help` and usage
    // errors end the dispatch before any password prompt.
    const std::string program = "pash " + info.name;
    ParseResult parsed =
        Parse(entry.spec, program, info.summary, std::vector<std::string>(std::next(args.begin()), args.end()));
    switch (parsed.status)
    {
    case ParseResult::Status::Help:
        _console.Out() << parsed.text;
        return sdk::ExitCode::Ok;
    case ParseResult::Status::Error:
        Report(info.name, parsed.text, "run 'pash help " + info.name + "' for usage");
        return sdk::ExitCode::Usage;
    case ParseResult::Status::Ok:
        break;
    }
    const sdk::Arguments& arguments = parsed.arguments;

    // 4. Access. Profiles, unlocking and transactions arrive with the session model (roadmap phase 3); until then
    // only commands that need nothing can run.
    const sdk::Access need = std::max(info.access, entry.command->Required(arguments));
    if (need != sdk::Access::None)
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "needs '" + std::string(sdk::ToString(need)) + "' access, which is not implemented yet",
                         "profiles and vault unlocking arrive in roadmap phase 3");
    }

    // 5. Run with exactly the granted access.
    ContextImpl context(_shell, _console, need);
    return entry.command->Run(context, arguments);
}

} // namespace pash::shell
