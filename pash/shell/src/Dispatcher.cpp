#include "Dispatcher.h"

#include "ContextImpl.h"

#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <algorithm>
#include <exception>
#include <iterator>
#include <memory>
#include <ostream>
#include <stdexcept>

namespace pash::shell
{

Dispatcher::Dispatcher(Shell& shell, const CommandRegistry& registry, console::Console& console) noexcept
    : _shell(shell), _registry(registry), _console(console)
{
}

void Dispatcher::ConfigureApp(CLI::App& app, const sdk::CommandInfo& info)
{
    app.name("pash " + info.name);
    app.description(info.summary);
    app.allow_windows_style_options(false);
}

void Dispatcher::Report(std::string_view command, std::string_view message, std::string_view hint) const
{
    std::ostream& err = _console.Err();
    err << "pash: ";
    if (!command.empty())
    {
        err << command << ": ";
    }
    err << message << '\n';
    if (!hint.empty())
    {
        err << "hint: " << hint << '\n';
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

    // 3. Define and parse on a fresh invocation and App. The invocation is declared first so that it outlives the
    // App, whose options are bound to its members.
    std::unique_ptr<sdk::Invocation> invocation = entry.command->NewInvocation();
    if (!invocation)
    {
        throw std::runtime_error("NewInvocation() returned null");
    }
    CLI::App app;
    ConfigureApp(app, info);
    invocation->Define(app);

    try
    {
        // CLI11's vector overload consumes arguments from the back, so pass them reversed, without the command name.
        std::vector<std::string> arguments(args.rbegin(), std::prev(args.rend()));
        app.parse(arguments);
    }
    catch (const CLI::ParseError& e)
    {
        if (e.get_exit_code() == 0)
        {
            app.exit(e, _console.Out(), _console.Err()); // --help: prints the usage
            return sdk::ExitCode::Ok;
        }
        Report(info.name, e.what(), "run 'pash help " + info.name + "' for usage");
        return sdk::ExitCode::Usage;
    }

    // 4. Access. Profiles, unlocking and transactions arrive with the session model (roadmap phase 3); until then
    // only commands that need nothing can run.
    const sdk::Access need = std::max(info.access, invocation->Required());
    if (need != sdk::Access::None)
    {
        throw sdk::Error(sdk::ExitCode::Error,
                         "needs '" + std::string(sdk::ToString(need)) + "' access, which is not implemented yet",
                         "profiles and vault unlocking arrive in roadmap phase 3");
    }

    // 5. Run with exactly the granted access.
    ContextImpl context(_shell, _console, need);
    return invocation->Run(context);
}

} // namespace pash::shell
