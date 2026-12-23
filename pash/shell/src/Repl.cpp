#include "Repl.h"

#include "Shell.h"
#include "Tokenizer.h"
#include "builtins/Banner.h"
#include "platform/Platform.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Error.h>
#include <pash/console/Prompt.h>
#include <pash/console/Prompts.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/core/Error.h>
#include <pash/sdk/Error.h>

#include <chrono>
#include <iostream>
#include <span>
#include <utility>

namespace pash::shell
{

namespace
{

/// `<profile>:<group>$ `, the profile in green and the group in blue (ARCHITECTURE.md §4.7, §8.4).
constexpr std::string_view kPs1 = "\\[\\e[1;32m\\]\\u\\[\\e[0m\\]:\\[\\e[1;34m\\]\\w\\[\\e[0m\\]$ ";

/**
 * @brief Wipe a command line and its words once they are done with: they may hold a value typed on the line.
 */
void Wipe(std::string& line, std::vector<std::string>& words) noexcept
{
    algo::SecureWipe(line.data(), line.size());
    for (std::string& word : words)
    {
        algo::SecureWipe(word.data(), word.size());
    }
}

/**
 * @brief Restores the session's scope and mode when a nested shell ends, however it ends.
 */
class ScopeGuard
{
public:
    ScopeGuard(SessionImpl& session, std::optional<core::VaultPath> scope)
        : _session(session), _scope(session.Scope()), _interactive(session.IsInteractive())
    {
        _session.SetScope(std::move(scope));
        _session.SetInteractive(true);
    }

    ScopeGuard(const ScopeGuard&) = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;

    ~ScopeGuard()
    {
        _session.SetScope(std::move(_scope));
        _session.SetInteractive(_interactive);
    }

private:
    SessionImpl& _session;
    std::optional<core::VaultPath> _scope;
    bool _interactive;
};

} // namespace

Repl::Repl(Shell& shell)
    : _shell(shell), _editor(shell.GetConsole().GetTerminal(), std::cin, &shell.GetConsole().Err()),
      _completer(shell.Registry(), shell.GetSession(), shell.Profiles())
{
    _editor.SetColor(shell.GetConsole().TerminalColor());
    _editor.SetCompleter([this](std::string_view line, std::size_t cursor) {
        return _completer.Complete(line, cursor, _frames.empty() ? DispatchMode::Repl() : _frames.back().mode);
    });
    _shell.SetHistory(&_editor.GetHistory());
}

Repl::~Repl()
{
    _shell.SetHistory(nullptr);
}

int Repl::Run()
{
    SessionImpl& session = _shell.GetSession();
    session.SetInteractive(true);
    if (!_shell.Options().quiet && _shell.Settings().banner)
    {
        PrintBanner();
    }
    if (const auto stop = ChooseProfile())
    {
        return *stop;
    }

    // The vault stays locked until the first command that needs it, unless .pash.conf asks to unlock at once.
    // Either way it goes through the same pipeline as any command.
    if (_shell.Settings().unlockAtStart)
    {
        const sdk::ExitCode unlocked = _shell.GetDispatcher().Dispatch({ "unlock" }, DispatchMode::Repl());
        if (unlocked != sdk::ExitCode::Ok)
        {
            session.Lock();
            return static_cast<int>(unlocked);
        }
    }

    const int code = Loop({ std::nullopt, DispatchMode::Repl() });
    session.Lock();
    session.ClearVariables();
    return code;
}

void Repl::PrintBanner()
{
    console::Console& console = _shell.GetConsole();
    console::Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        return;
    }
    builtins::banner::PreambleInfo info;
    info.home = _shell.Home().directory.string();
    info.homeSource = std::string(ToString(_shell.Home().source));
    for (const PluginRecord& record : _shell.Plugins().Records())
    {
        if (record.builtin)
        {
            continue;
        }
        if (record.status == PluginStatus::Loaded)
        {
            ++info.plugins;
        }
        else if (record.Failed())
        {
            ++info.pluginProblems;
        }
    }
    console.Flush(); // the warnings of start-up come first
    terminal->Write(builtins::banner::Preamble(info, terminal->Size(), console.TerminalColor()));
}

std::optional<int> Repl::OfferProfile()
{
    console::Console& console = _shell.GetConsole();
    if (!console::Confirm(console, "There is no profile yet. Create one now?", true))
    {
        return std::nullopt;
    }

    Dispatcher& dispatcher = _shell.GetDispatcher();
    std::string name = _shell.GetSession().RequestedProfile().value_or("");
    for (;;)
    {
        name = console::ReadLine(console, "Name of the new profile: ", name);
        try
        {
            ProfileStore::ValidateName(name);
            break;
        }
        catch (const core::Error& e)
        {
            dispatcher.Report({}, e.what());
        }
    }

    // Through the dispatcher, as if typed: `profile create` asks for the password twice and reports its own errors.
    const sdk::ExitCode created = dispatcher.Dispatch({ "profile", "create", name }, DispatchMode::Repl());
    if (created != sdk::ExitCode::Ok)
    {
        return static_cast<int>(created);
    }
    _shell.GetSession().UseProfile(name);
    return std::nullopt;
}

std::optional<int> Repl::ChooseProfile()
{
    SessionImpl& session = _shell.GetSession();
    Dispatcher& dispatcher = _shell.GetDispatcher();

    std::vector<std::string> names;
    for (const ProfileEntry& profile : _shell.Profiles().List())
    {
        if (profile.state != ProfileState::Legacy)
        {
            names.push_back(profile.name);
        }
    }

    try
    {
        if (names.empty())
        {
            if (const auto stop = OfferProfile())
            {
                return stop;
            }
            if (session.CurrentProfile())
            {
                return std::nullopt; // created
            }
            // Declined: the usual error, below.
        }

        std::string name;
        try
        {
            name = session.ResolveProfile();
        }
        catch (const sdk::Error&)
        {
            if (names.size() < 2)
            {
                throw;
            }
            // Several profiles and no rule to choose: ask, since a user is at the terminal.
            name = names[console::Choose(_shell.GetConsole(), "Which profile?", std::span<const std::string>(names))];
        }
        session.UseProfile(name);
        return std::nullopt;
    }
    catch (const sdk::Error& e)
    {
        dispatcher.Report({}, e.what(), e.Hint());
        return static_cast<int>(e.Code());
    }
    catch (const core::Error& e)
    {
        dispatcher.Report({}, e.what());
        return static_cast<int>(sdk::ExitCode::Error);
    }
    catch (const console::InterruptedError&)
    {
        return static_cast<int>(sdk::ExitCode::Interrupted);
    }
    catch (const console::Error& e)
    {
        dispatcher.Report({}, e.what());
        return static_cast<int>(sdk::ExitCode::Error);
    }
}

sdk::ExitCode Repl::RunNested(const sdk::NestedShellSpec& spec)
{
    if (!_shell.GetConsole().IsInteractive())
    {
        throw sdk::Error(sdk::ExitCode::NeedsInteraction, "a nested shell needs a terminal");
    }
    const ScopeGuard scope(_shell.GetSession(), spec.scope);
    return static_cast<sdk::ExitCode>(Loop({ spec.prompt, DispatchMode::Nested(spec.filter) }));
}

int Repl::Loop(const Frame& frame)
{
    _frames.push_back(frame);

    struct Pop
    {
        std::vector<Frame>& frames;

        ~Pop()
        {
            frames.pop_back();
        }
    } pop{ _frames };

    console::Console& console = _shell.GetConsole();
    SessionImpl& session = _shell.GetSession();
    Dispatcher& dispatcher = _shell.GetDispatcher();

    int last = 0;
    std::string pending; // the line typed so far when auto-lock struck
    for (;;)
    {
        // Read for every line: `config` may have changed them.
        const std::chrono::minutes autoLock = _shell.Settings().autoLock;
        _editor.SetColor(console.TerminalColor());

        console::ReadOptions options;
        options.initial = pending;
        if (autoLock.count() > 0 && session.IsUnlocked())
        {
            options.timeout = std::chrono::duration_cast<std::chrono::milliseconds>(autoLock);
        }
        console.Flush(); // whatever the last command printed comes before the prompt

        console::ReadResult read = _editor.ReadLine(Prompt(frame), options);
        algo::SecureWipe(pending.data(), pending.size());
        pending.clear();

        switch (read.status)
        {
        case console::ReadStatus::Eof:
            return last;
        case console::ReadStatus::Interrupted:
            continue; // the editor showed ^C; start a fresh line
        case console::ReadStatus::Timeout:
            session.Lock();
            if (!_shell.Options().quiet)
            {
                console.Err() << console::Styled{ "pash:", console::styles::Hint } << " locked after "
                              << autoLock.count() << (autoLock.count() == 1 ? " minute" : " minutes")
                              << " without input\n";
            }
            pending = std::move(read.text);
            continue;
        case console::ReadStatus::Line:
            break;
        }

        std::vector<std::string> words;
        try
        {
            words = Tokenize(read.text, session.LineExpansions());
        }
        catch (const sdk::Error& e)
        {
            dispatcher.Report({}, e.what(), e.Hint());
            last = static_cast<int>(sdk::ExitCode::Usage);
            Wipe(read.text, words);
            continue;
        }
        if (!words.empty())
        {
            last = static_cast<int>(dispatcher.Dispatch(words, frame.mode));
        }
        Wipe(read.text, words);

        if (const auto code = _shell.TakeExitRequest())
        {
            return *code;
        }
    }
}

std::string Repl::Prompt(const Frame& frame) const
{
    if (frame.prompt)
    {
        // A plugin's prompt: plain text, with control characters made visible.
        return console::EscapeControls(*frame.prompt);
    }
    const SessionImpl& session = _shell.GetSession();
    console::PromptValues values;
    values.user = session.CurrentProfile().value_or("");
    values.host = platform::HostName();
    values.cwd = session.Cwd().ToString();
    return console::ExpandPrompt(kPs1, values, _shell.GetConsole().TerminalColor() != console::ColorDepth::None);
}

} // namespace pash::shell
