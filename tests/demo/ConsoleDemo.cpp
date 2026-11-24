// pash-console-demo: try the console library by hand. Built with the tests, never installed.
//
//   build/debug/tests/pash-console-demo    (on Windows: next to pash.exe)
//
// Type `help` for the commands. Everything the library offers is reachable from here: the PS1 prompt, the line
// editor with history, search and completion, hidden and confirmed input, the multi-line area, confirmations,
// menus, colors, the spinner, the progress bar, tables and trees, and a key tester for checking which key
// combinations a terminal sends.

#include <pash/algo/SecureString.h>
#include <pash/console/Console.h>
#include <pash/console/Error.h>
#include <pash/console/LineEditor.h>
#include <pash/console/Progress.h>
#include <pash/console/Prompt.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>
#include <pash/console/Style.h>
#include <pash/console/Table.h>
#include <pash/console/Terminal.h>
#include <pash/console/Text.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(PASH_PLATFORM_POSIX)
#include <unistd.h>
#endif

namespace
{

using namespace pash;
using namespace pash::console;

struct DemoCommand
{
    const char* name;
    const char* help;
};

constexpr DemoCommand kCommands[] = {
    { "help", "list the commands" },
    { "keys", "show the key events the terminal sends, until Ctrl-C" },
    { "colors", "show the styles and colors" },
    { "cd", "cd GROUP: change the directory shown in the prompt" },
    { "ps1", "ps1 STRING: change the prompt (bash escapes: \\u \\h \\w \\W \\t \\[ \\] \\e …)" },
    { "line", "edit a line, starting from the last answer" },
    { "secret", "enter a new password twice, then reveal it" },
    { "confirm", "answer a yes-or-no question" },
    { "choose", "pick from a menu" },
    { "edit", "edit notes in the multi-line area (Ctrl-D to finish)" },
    { "spin", "spin SECONDS: a spinner while waiting" },
    { "progress", "a progress bar" },
    { "table", "a table with wide characters" },
    { "tree", "a tree" },
    { "history", "show the history (history -c clears it)" },
    { "clear", "clear the screen" },
    { "exit", "leave the demo" },
};

std::string Environment(const char* name, const char* fallback)
{
#if defined(_MSC_VER)
#pragma warning(suppress : 4996) // getenv is fine for a demo
#endif
    const char* value = std::getenv(name);
    return value && *value ? value : fallback;
}

std::string Hostname()
{
#if defined(PASH_PLATFORM_POSIX)
    char name[256] = {};
    if (gethostname(name, sizeof(name) - 1) == 0 && name[0] != '\0')
    {
        return name;
    }
    return "localhost";
#else
    return Environment("COMPUTERNAME", "localhost");
#endif
}

std::vector<std::string> Split(std::string_view line)
{
    std::vector<std::string> words;
    std::istringstream in{ std::string(line) };
    for (std::string word; in >> word;)
    {
        words.push_back(word);
    }
    return words;
}

std::string Join(const std::vector<std::string>& words, std::size_t from)
{
    std::string joined;
    for (std::size_t i = from; i < words.size(); ++i)
    {
        joined += (i > from ? " " : "") + words[i];
    }
    return joined;
}

Completion CompleteCommand(std::string_view line, std::size_t cursor)
{
    Completion completion;
    const std::string_view before = line.substr(0, cursor);
    if (before.find(' ') != std::string_view::npos)
    {
        return completion; // only the command name is completed
    }
    completion.end = cursor;
    for (const DemoCommand& command : kCommands)
    {
        if (std::string_view(command.name).starts_with(before))
        {
            completion.candidates.push_back({ command.name, {} });
        }
    }
    return completion;
}

void Help(Console& console)
{
    Table table({ { "Command" }, { "What it does" } });
    for (const DemoCommand& command : kCommands)
    {
        table.AddRow({ Cell(command.name, styles::Strong), Cell(command.help) });
    }
    table.Print(console.Out());
    console.Out() << "\nEditing: Ctrl-A/E, Ctrl/Alt+arrows, Alt-B/F, Ctrl-W, Alt-D, Ctrl-K/U/Y, Ctrl-T, Ctrl-_,\n"
                     "history on the arrows, Ctrl-R to search it, Tab to complete, Ctrl-L to clear.\n";
}

void Keys(Console& console)
{
    Terminal* terminal = console.GetTerminal();
    if (!terminal)
    {
        throw NoTerminalError();
    }
    console.Err() << "Press keys; Ctrl-C ends.\n";
    console.Flush();
    const RawMode raw(*terminal);
    for (;;)
    {
        const std::optional<KeyEvent> key = terminal->ReadKey(std::nullopt);
        if (!key || key->key == Key::Closed || key->IsCtrl('c'))
        {
            break;
        }
        terminal->Write("  " + ToString(*key) + "\r\n");
    }
}

void Colors(Console& console)
{
    std::ostream& out = console.Out();
    const std::array<std::pair<const char*, Style>, 11> named{ {
        { "error", styles::Error },
        { "warning", styles::Warning },
        { "hint", styles::Hint },
        { "success", styles::Success },
        { "muted", styles::Muted },
        { "strong", styles::Strong },
        { "selected", styles::Selected },
        { "group", styles::Group },
        { "entry", styles::Entry },
        { "field", styles::Field },
        { "sensitive", styles::Sensitive },
    } };
    for (const auto& [name, style] : named)
    {
        out << Styled{ name, style } << ' ';
    }
    out << "\n";
    for (std::uint8_t i = 0; i < 16; ++i)
    {
        out << Styled{ "  ", Style().Bg(Color::Basic(i)) };
    }
    out << "  16 colors\n";
    for (int i = 0; i < 24; ++i)
    {
        out << Styled{ " ", Style().Bg(Color::Indexed(static_cast<std::uint8_t>(232 + i))) };
    }
    out << "  256-color gray ramp\n";
    for (int i = 0; i < 32; ++i)
    {
        const auto level = static_cast<std::uint8_t>(i * 8);
        out << Styled{ " ", Style().Bg(Color::Rgb(level, 64, static_cast<std::uint8_t>(255 - level))) };
    }
    out << "  24-bit, approximated where the terminal shows less\n";
    out << Styled{ "bold", Style().Bold() } << ' ' << Styled{ "dim", Style().Dim() } << ' '
        << Styled{ "italic", Style().Italic() } << ' ' << Styled{ "underline", Style().Underline() } << ' '
        << Styled{ "reverse", Style().Reverse() } << '\n';
}

void Secret(Console& console)
{
    algo::SecureString password;
    algo::SecureString scratch;
    SecretSinkFor passwordSink(password);
    SecretSinkFor scratchSink(scratch);
    ReadSecretConfirmed(console, "New password: ", "Repeat it: ", passwordSink, scratchSink);
    console.Out() << "Got " << password.Size() << " bytes, shown as " << Mask(password.View()) << ".\n";
    if (Confirm(console, "Reveal it?"))
    {
        Reveal(console, "Your password", password.View());
    }
}

void Spin(Console& console, double seconds)
{
    Spinner spinner(console, "Deriving the key (Argon2id)...");
    const auto total = std::chrono::milliseconds(static_cast<long long>(seconds * 1000));
    std::this_thread::sleep_for(total / 2);
    spinner.Println("halfway there");
    spinner.SetMessage("Opening the vault...");
    std::this_thread::sleep_for(total / 2);
    spinner.Succeed("Unlocked");
}

void Progress(Console& console)
{
    ProgressBar bar(console, "Importing", 250);
    for (int i = 0; i <= 250; ++i)
    {
        bar.Update(static_cast<std::uint64_t>(i));
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    bar.Finish("Imported 250 entries");
}

void ShowTable(Console& console)
{
    Table table({ { "Field" }, { "Value" }, { "Size", Align::Right } });
    table.AddRow({ Cell("url", styles::Field), Cell("https://github.com"), Cell("18") });
    table.AddRow({ Cell("user", styles::Field), Cell("alice"), Cell("5") });
    table.AddRow({ Cell("password", styles::Field), Cell(std::string(Mask("x")), styles::Sensitive), Cell("?") });
    table.AddRow({ Cell("\xE5\xA4\x87\xE6\xB3\xA8", styles::Field),
                   Cell("\xE4\xB8\xAD\xE6\x96\x87\xE5\xAF\xB9\xE9\xBD\x90"), Cell("12") });
    table.Print(console.Out());
}

void ShowTree(Console& console)
{
    TreeNode root{ "/", styles::Group, {} };
    root.children.push_back(
        { "work", styles::Group, { { "github", styles::Entry, {} }, { "gitlab", styles::Entry, {} } } });
    root.children.push_back({ "personal", styles::Group, { { "mail", styles::Entry, {} } } });
    root.children.push_back({ "wifi", styles::Entry, {} });
    TreeOptions options;
    options.unicode = console.Unicode();
    PrintTree(console.Out(), root, options);
}

} // namespace

int main()
{
    InitializeTerminal();
    Console console = Console::Standard();

    Terminal* terminal = console.GetTerminal();
    const bool editing = terminal && IsTty(Stream::In) && terminal->SupportsVt();
    LineEditor editor(editing ? terminal : nullptr, std::cin, editing ? nullptr : &std::cerr);
    editor.SetColor(console.TerminalColor());
    editor.SetCompleter(&CompleteCommand);

    PromptValues values;
    values.user = Environment("USER", Environment("USERNAME", "demo").c_str());
    values.host = Hostname();
    values.cwd = "/work";
    std::string ps1 = "\\[\\e[1;32m\\]\\u@\\h\\[\\e[0m\\]:\\[\\e[1;34m\\]\\w\\[\\e[0m\\]\\$ ";
    std::string lastLine = "edit me";
    std::string notes = "Notes can span\nseveral lines.";

    console.Err() << Styled{ "pash console demo", styles::Strong } << ": type 'help', Tab completes, Ctrl-D leaves.\n";
    if (!editing)
    {
        console.Err() << "(no terminal with escape sequences: reading plain lines)\n";
    }

    for (;;)
    {
        values.now = std::chrono::system_clock::now();
        const ReadResult read = editor.ReadLine(ExpandPrompt(ps1, values, console.TerminalColor() != ColorDepth::None));
        if (read.status == ReadStatus::Eof)
        {
            break;
        }
        if (read.status != ReadStatus::Line)
        {
            continue;
        }
        const std::vector<std::string> words = Split(read.text);
        if (words.empty())
        {
            continue;
        }
        const std::string& command = words.front();
        try
        {
            if (command == "exit" || command == "quit")
            {
                break;
            }
            if (command == "help")
            {
                Help(console);
            }
            else if (command == "keys")
            {
                Keys(console);
            }
            else if (command == "colors")
            {
                Colors(console);
            }
            else if (command == "cd")
            {
                std::string path = words.size() > 1 ? words[1] : "/";
                if (!path.starts_with('/'))
                {
                    path = (values.cwd == "/" ? "/" : values.cwd + "/") + path;
                }
                values.cwd = path;
            }
            else if (command == "ps1")
            {
                ps1 = words.size() > 1 ? Join(words, 1) + " " : "\\u:\\w> ";
            }
            else if (command == "line")
            {
                lastLine = ReadLine(console, "Your answer: ", lastLine);
                console.Out() << "You said: " << EscapeControls(lastLine) << '\n';
            }
            else if (command == "secret")
            {
                Secret(console);
            }
            else if (command == "confirm")
            {
                console.Out() << (Confirm(console, "Do you like this console?", true) ? "Thanks!" : "Noted.") << '\n';
            }
            else if (command == "choose")
            {
                const std::array<std::string, 4> profiles{ "alice", "bob", "carol", "\xE5\xBC\xA0\xE4\xB8\x89" };
                const std::size_t chosen = Choose(console, "Pick a profile:", profiles);
                console.Out() << "Profile " << profiles[chosen] << ".\n";
            }
            else if (command == "edit")
            {
                notes = EditText(console, "notes: ", notes);
                console.Out() << Styled{ "Saved:", styles::Success } << '\n' << EscapeControls(notes, true) << '\n';
            }
            else if (command == "spin")
            {
                Spin(console, words.size() > 1 ? std::atof(words[1].c_str()) : 2.0);
            }
            else if (command == "progress")
            {
                Progress(console);
            }
            else if (command == "table")
            {
                ShowTable(console);
            }
            else if (command == "tree")
            {
                ShowTree(console);
            }
            else if (command == "history")
            {
                if (words.size() > 1 && words[1] == "-c")
                {
                    editor.GetHistory().Clear();
                }
                for (std::size_t i = 0; i < editor.GetHistory().Size(); ++i)
                {
                    console.Out() << "  " << i + 1 << "  " << EscapeControls(editor.GetHistory().At(i)) << '\n';
                }
            }
            else if (command == "clear")
            {
                if (terminal)
                {
                    terminal->Write("\x1b[H\x1b[2J");
                }
            }
            else
            {
                console.Err() << Styled{ "demo: " + EscapeControls(command) + ":", styles::Error }
                              << " unknown command\n"
                              << Styled{ "hint:", styles::Hint } << " type 'help'\n";
            }
        }
        catch (const InterruptedError&)
        {
            console.Err() << Styled{ "cancelled", styles::Muted } << '\n';
        }
        catch (const Error& e)
        {
            console.Err() << Styled{ "error:", styles::Error } << ' ' << e.what() << '\n';
        }
        console.Flush();
    }
    return 0;
}
