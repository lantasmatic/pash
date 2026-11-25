// exit, clear, flush, history, lock and unlock: the interactive shell's own commands.

#include "ContextImpl.h"
#include "SessionImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"

#include <pash/console/History.h>
#include <pash/console/Terminal.h>
#include <pash/console/Text.h>
#include <pash/sdk/sdk.h>

#include <iomanip>
#include <ostream>

namespace pash::shell::builtins
{

using sdk::ExitCode;

// ---------- exit

ExitCommand::ExitCommand()
    : BuiltinCommand("exit", category::Shell, "Leave the interactive shell, or the nested shell of 'edit'",
                     { "quit", "q" }, sdk::Access::None, sdk::CommandFlag::ReplOnly | sdk::CommandFlag::EntryScoped)
{
}

void ExitCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("code", "Exit status of pash").Integer(0, 255).Placeholder("CODE");
}

ExitCode ExitCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    const auto code = args.GetInteger("code");
    ContextImpl::From(ctx).GetShell().RequestExit(static_cast<int>(code.value_or(0)));
    return ExitCode::Ok;
}

// ---------- clear

ClearCommand::ClearCommand()
    : BuiltinCommand("clear", category::Shell, "Clear the screen", { "cls" }, sdk::Access::None,
                     sdk::CommandFlag::ReplOnly | sdk::CommandFlag::EntryScoped)
{
}

ExitCode ClearCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    console::Console& console = ctx.GetConsole();
    console::Terminal* terminal = console.GetTerminal();
    if (terminal && terminal->SupportsVt())
    {
        console.Flush();
        // Home, erase the screen, and erase the scrollback too, which may still show secrets.
        terminal->Write("\x1b[H\x1b[2J\x1b[3J");
    }
    return ExitCode::Ok;
}

// ---------- flush

FlushCommand::FlushCommand()
    : BuiltinCommand("flush", category::Shell, "Forget the results $0 to $9, such as passwords from 'generate'",
                     { "fl" }, sdk::Access::None, sdk::CommandFlag::ReplOnly | sdk::CommandFlag::EntryScoped)
{
}

ExitCode FlushCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    ContextImpl::From(ctx).GetSessionImpl().ClearResults();
    return ExitCode::Ok;
}

// ---------- history

HistoryCommand::HistoryCommand()
    : BuiltinCommand("history", category::Shell, "Show the command history, or forget it with -c", {},
                     sdk::Access::None, sdk::CommandFlag::ReplOnly)
{
}

void HistoryCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Flag("clear", "-c,--clear", "Forget every line");
}

ExitCode HistoryCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    console::History* history = ContextImpl::From(ctx).GetShell().GetHistory();
    if (!history)
    {
        throw sdk::Error(ExitCode::Error, "this shell keeps no history");
    }
    if (args.Flag("clear"))
    {
        history->Clear();
        return ExitCode::Ok;
    }
    std::ostream& out = ctx.GetConsole().Out();
    for (std::size_t i = 0; i < history->Size(); ++i)
    {
        out << std::right << std::setw(5) << (i + 1) << "  " << console::EscapeControls(history->At(i)) << '\n';
    }
    return ExitCode::Ok;
}

// ---------- lock

LockCommand::LockCommand()
    : BuiltinCommand("lock", category::Shell, "Forget the master password and the decrypted vault now", {},
                     sdk::Access::None, sdk::CommandFlag::ReplOnly)
{
}

ExitCode LockCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    SessionImpl& session = ContextImpl::From(ctx).GetSessionImpl();
    const bool wasUnlocked = session.IsUnlocked();
    session.Lock();
    Notice(ctx, wasUnlocked ? "locked; the next vault command asks for the master password" : "already locked");
    return ExitCode::Ok;
}

// ---------- unlock

UnlockCommand::UnlockCommand()
    : BuiltinCommand("unlock", category::Shell, "Unlock the vault now, rather than at the next vault command", {},
                     sdk::Access::Read, sdk::CommandFlag::ReplOnly)
{
}

ExitCode UnlockCommand::Run(sdk::Context& ctx, const sdk::Arguments&) const
{
    // The dispatcher unlocked the vault to grant Read access; there is nothing left to do.
    Notice(ctx, "unlocked '" + ctx.GetProfile().name + "'");
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
