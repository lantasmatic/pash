#include "Dispatcher.h"

#include "ArgParser.h"
#include "ContextImpl.h"
#include "Shell.h"
#include "Tokenizer.h"

#include <pash/console/Error.h>
#include <pash/console/Prompts.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/core/Transaction.h>
#include <pash/sdk/Error.h>

#include <algorithm>
#include <exception>
#include <iterator>
#include <ostream>
#include <string>

namespace pash::shell
{

namespace
{

/**
 * @brief The command line as the user could type it again, safe to show on a terminal.
 */
std::string ShowCommandLine(const std::vector<std::string>& args)
{
    std::string line;
    for (const std::string& arg : args)
    {
        if (!line.empty())
        {
            line += ' ';
        }
        line += QuoteWord(arg);
    }
    return console::EscapeControls(line);
}

/**
 * @brief Locks the session when a one-shot dispatch ends, however it ends (ARCHITECTURE.md §5.3, step 7).
 */
class OneShotWipe
{
public:
    OneShotWipe(SessionImpl& session, bool active) noexcept : _session(session), _active(active)
    {
    }

    OneShotWipe(const OneShotWipe&) = delete;
    OneShotWipe& operator=(const OneShotWipe&) = delete;

    ~OneShotWipe()
    {
        if (_active)
        {
            _session.Lock();
        }
    }

private:
    SessionImpl& _session;
    bool _active;
};

} // namespace

Dispatcher::Dispatcher(const CommandRegistry& registry, console::Console& console, SessionImpl& session,
                       ServicesImpl& services, Shell* shell) noexcept
    : _registry(registry), _console(console), _session(session), _services(services), _shell(shell)
{
}

void Dispatcher::SetAssumeYes(bool yes) noexcept
{
    _assumeYes = yes;
}

bool Dispatcher::AssumeYes() const noexcept
{
    return _assumeYes;
}

bool Dispatcher::Offered(const RegisteredCommand& entry, DispatchMode mode)
{
    return mode.kind != DispatchMode::Kind::Nested || (entry.flags & mode.filter) == mode.filter;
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
    err << console::Styled{ prefix, console::styles::Error } << ' ' << console::LinkedText{ message } << '\n';
    if (!hint.empty())
    {
        err << console::Styled{ "hint:", console::styles::Hint } << ' ' << console::LinkedText{ hint } << '\n';
    }
}

void Dispatcher::Warn(std::string_view command, std::string_view message) const
{
    std::string prefix = "pash:";
    if (!command.empty())
    {
        prefix += " ";
        prefix += command;
        prefix += ":";
    }
    _console.Err() << console::Styled{ prefix + " warning:", console::styles::Warning } << ' '
                   << console::LinkedText{ message } << '\n';
}

sdk::ExitCode Dispatcher::Dispatch(const std::vector<std::string>& args, DispatchMode mode)
{
    const OneShotWipe wipe(_session, mode.kind == DispatchMode::Kind::OneShot);

    if (args.empty())
    {
        Report({}, "no command given", "run 'pash help' to list commands");
        return sdk::ExitCode::Usage;
    }

    const RegisteredCommand* entry = _registry.Find(args.front());
    if (!entry)
    {
        const auto suggestion = _registry.Suggest(args.front());
        Report(console::EscapeControls(args.front()), "unknown command",
               suggestion ? "did you mean '" + *suggestion + "'?" : "run 'pash help' to list commands");
        return sdk::ExitCode::Usage;
    }

    const sdk::ExitCode code = Invoke(*entry, args, mode);
    // A command that waited too long for a key asked for this (Session::RequestLock()). Its lock and its transaction
    // are gone by now.
    if (_session.TakeLockRequest())
    {
        _session.Lock();
        if (!_shell || !_shell->Options().quiet)
        {
            const std::string after =
                _shell ? " after " + std::to_string(_shell->Settings().autoLock.count()) + " minutes" : std::string();
            _console.Err() << console::Styled{ "pash:", console::styles::Hint } << " locked" << after
                           << " without input\n";
        }
    }
    return code;
}

sdk::ExitCode Dispatcher::Invoke(const RegisteredCommand& command, const std::vector<std::string>& args,
                                 DispatchMode mode)
{
    const RegisteredCommand* entry = &command;
    // Every call into plugin code happens inside Run(), so this is the boundary of §9.6. Messages are copied out
    // (printed) inside the handlers; nothing thrown by a plugin outlives them.
    try
    {
        return Run(*entry, args, mode);
    }
    catch (const sdk::AccessDenied& e)
    {
        // Before sdk::Error, which it derives from: the plugin declared too low a level.
        Report(entry->name, "internal error: plugin '" + entry->plugin + "' declared access " +
                                std::string(sdk::ToString(e.Granted())) + " but requested " +
                                std::string(sdk::ToString(e.Requested())));
        return sdk::ExitCode::Error;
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

sdk::ExitCode Dispatcher::Run(const RegisteredCommand& entry, const std::vector<std::string>& args, DispatchMode mode)
{
    const sdk::CommandInfo& info = entry.command->Info();

    // 1. The nested shell offers only its own commands.
    if (!Offered(entry, mode))
    {
        throw sdk::Error(sdk::ExitCode::Usage, "not available in this nested shell", "run 'exit' to leave it");
    }

    // 2. Parse against the spec the command declared at registration. No plugin code runs here. `--help` and usage
    // errors end the dispatch before any password prompt.
    const std::string program = "pash " + info.name;
    ParseResult parsed =
        Parse(entry.spec, program, info.summary, std::vector<std::string>(std::next(args.begin()), args.end()),
              ParseOptions{ .scoped = _session.Scope().has_value() });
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

    // 3. What this invocation needs, now that the arguments are known.
    const sdk::Access need = std::max(info.access, entry.command->Required(arguments));
    const std::uint32_t flags = info.flags | entry.command->Flags(arguments);
    if ((flags & sdk::CommandFlag::ReplOnly) && !mode.Interactive())
    {
        throw sdk::Error(sdk::ExitCode::Usage, "only available in the interactive shell",
                         "run 'pash' on a terminal to start it");
    }
    if ((flags & sdk::CommandFlag::Interactive) && !_console.IsInteractive())
    {
        throw sdk::Error(sdk::ExitCode::NeedsInteraction, "needs a terminal", "run it from a terminal");
    }

    // 4. Confirm before taking any lock: nobody else waits while the user decides.
    if ((flags & sdk::CommandFlag::Destructive) && !_assumeYes)
    {
        if (!_console.GetTerminal())
        {
            throw sdk::Error(sdk::ExitCode::NeedsInteraction,
                             "cannot be undone and needs a confirmation, but there is no terminal to ask",
                             "pass --yes to confirm");
        }
        if (!console::Confirm(_console, "Run '" + ShowCommandLine(args) + "'? It cannot be undone.", false))
        {
            Report(info.name, "cancelled");
            return sdk::ExitCode::Error;
        }
    }

    // 5. Profile, lock, unlock, stale check.
    Grant grant = _session.Ensure(need, flags);
    if (grant.reloaded)
    {
        _console.Err() << console::Styled{ "pash:", console::styles::Hint }
                       << " the vault changed on disk and was reloaded\n";
    }
    const auto cwdMoved = [this] {
        _console.Err() << console::Styled{ "pash:", console::styles::Hint } << " the current group is gone; now in "
                       << console::EscapeControls(_session.Cwd().ToString()) << '\n';
    };
    if (grant.cwdMoved)
    {
        cwdMoved();
    }

    // 6. Run with exactly the granted access.
    ContextImpl context(_console, _session, _services, grant, _assumeYes, mode, _shell);
    if (need != sdk::Access::Write)
    {
        return entry.command->Run(context, arguments);
    }

    // 7. Write: all or nothing. The transaction rolls back on failure, on an exception, and when saving fails, so the
    // vault in memory never holds changes that are not on disk.
    core::UnlockedVault& unlocked = *grant.vault;
    core::Transaction transaction(unlocked.GetVault());
    const sdk::ExitCode code = entry.command->Run(context, arguments);
    if (code != sdk::ExitCode::Ok)
    {
        return code;
    }
    if (!transaction.Changed())
    {
        transaction.Commit();
    }
    else
    {
        const core::SaveResult saved = grant.store->Save(grant.lock, unlocked);
        if (!saved.backupError.empty())
        {
            Warn(info.name, "the vault was saved, but not its backup: " + saved.backupError);
        }
        transaction.Commit();

        // The command may have removed or moved the current group, or nodes that `$N` names.
        if (_session.RevalidatePaths())
        {
            cwdMoved();
        }
    }
    // What the command left for after the save, still under its lock (Context::AfterSave()).
    context.RunAfterSave();
    return code;
}

} // namespace pash::shell
