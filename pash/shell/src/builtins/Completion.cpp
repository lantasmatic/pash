#include "ContextImpl.h"
#include "Shell.h"
#include "builtins/Commands.h"
#include "platform/Platform.h"
#include <algorithm>
#include <filesystem>
#include <pash/algo/SecureString.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>
#include <pash/console/Text.h>
#include <pash/core/Files.h>
#include <regex>
#include <sstream>
#ifdef PASH_PLATFORM_WINDOWS
#include <windows.h>

#include <tlhelp32.h>
#else
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#endif
#endif

namespace pash::shell::builtins
{
namespace
{
namespace fs = std::filesystem;
using sdk::Error;
using sdk::ExitCode;

std::string Capture(std::vector<std::string> argv)
{
    algo::SecureString output;
    console::SecretSinkFor sink(output);
    platform::SpawnSpec spec;
    spec.argv = std::move(argv);
    spec.output = &sink;
    if (platform::Spawn(spec).exitCode != 0)
    {
        return {};
    }
    std::string result(sink.View());
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r'))
    {
        result.pop_back();
    }
    return result;
}

std::string Caller()
{
#ifdef PASH_PLATFORM_WINDOWS
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return {};
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD parent = 0;
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry))
    {
        if (entry.th32ProcessID == GetCurrentProcessId())
        {
            parent = entry.th32ParentProcessID;
            break;
        }
    }
    std::string name;
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry))
    {
        if (entry.th32ProcessID == parent)
        {
            if (!_wcsicmp(entry.szExeFile, L"pwsh.exe"))
            {
                name = "pwsh";
            }
            if (!_wcsicmp(entry.szExeFile, L"zsh.exe"))
            {
                name = "zsh";
            }
            if (!_wcsicmp(entry.szExeFile, L"bash.exe"))
            {
                name = "bash";
            }
            break;
        }
    }
    CloseHandle(snapshot);
    return name;
#else
#ifdef __APPLE__
    char buffer[PROC_PIDPATHINFO_MAXSIZE]{};
    if (proc_pidpath(getppid(), buffer, sizeof(buffer)) <= 0)
    {
        return {};
    }
    auto name = fs::path(buffer).filename().string();
#else
    std::error_code error;
    auto name = fs::read_symlink("/proc/" + std::to_string(getppid()) + "/exe", error).filename().string();
#endif
    return name == "bash" || name == "zsh" || name == "pwsh" ? name : "";
#endif
}

std::size_t Ask(sdk::Context& ctx, std::string_view question, const std::vector<std::string>& choices)
{
    auto& io = ctx.GetConsole();
    if (!io.ErrIsTerminal() || !io.GetTerminal())
    {
        throw Error(ExitCode::Usage, "cannot determine shell or startup file",
                    "specify bash, zsh or pwsh and --profile FILE");
    }
    return console::Choose(io, question, choices);
}

std::string Read(const fs::path& file)
{
    if (!fs::exists(file))
    {
        return {};
    }
    if (!fs::is_regular_file(file))
    {
        throw Error(ExitCode::Error, "expected a regular startup file");
    }
    auto data = core::ReadFile(file, 16 * 1024 * 1024);
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());
    if (text.find('\0') != std::string::npos)
    {
        throw Error(ExitCode::Error, "unsupported startup file encoding");
    }
    return text;
}

std::size_t FindMarker(std::string_view text, const std::string& marker, std::size_t offset = 0)
{
    while (offset < text.size())
    {
        auto end = text.find('\n', offset);
        auto line = text.substr(offset, end - offset);
        if (line.starts_with("# >>>>> " + marker + " ") || line.starts_with("# <<<<< " + marker + " ") ||
            line.starts_with("# " + marker + " begin") || line.starts_with("# " + marker + " end"))
        {
            return offset;
        }
        if (end == std::string_view::npos)
        {
            break;
        }
        offset = end + 1;
    }
    return std::string_view::npos;
}

fs::path Profile(sdk::Context& ctx, std::string_view shell, const std::string& marker)
{
    if (shell == "pwsh")
    {
        auto path = Capture({ "pwsh", "-NoLogo", "-NoProfile", "-NonInteractive", "-Command",
                              "[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false); "
                              "[Console]::Write($PROFILE.CurrentUserAllHosts)" });
        fs::path file(std::u8string(path.begin(), path.end()));
        if (!file.is_absolute())
        {
            throw Error(ExitCode::Usage, "cannot locate PowerShell profile", "use --profile FILE");
        }
        return file;
    }
    if (shell == "zsh")
    {
        auto dir = platform::GetEnvironment("ZDOTDIR");
        if (dir && !dir->empty())
        {
            return fs::path(std::u8string(dir->begin(), dir->end())) / ".zshrc";
        }
    }
    auto home = platform::UserHome(platform::GetEnvironment);
    if (!home)
    {
        throw Error(ExitCode::Usage, "cannot locate home directory", "use --profile FILE");
    }
    if (shell == "zsh")
    {
        return *home / ".zshrc";
    }
    std::vector<std::string> candidates, managed;
    for (auto name : { ".bashrc", ".bash_profile", ".bash_login", ".profile" })
    {
        auto path = *home / name;
        if (!fs::exists(path))
        {
            continue;
        }
        candidates.emplace_back(name);
        if (FindMarker(Read(path), marker) != std::string::npos)
        {
            managed.emplace_back(name);
        }
    }
    if (!managed.empty())
    {
        candidates = managed;
    }
    else if (candidates.size() > 1 && candidates.front() == ".bashrc")
    {
        static const std::regex source(
            R"re((^|[\n;])[ \t]*(source|\.)[ \t]+["']?(~|\$HOME|\$\{HOME\})/\.bashrc["']?([ \t;\r\n]|$))re");
        if (std::regex_search(Read(*home / candidates[1]), source))
        {
            return *home / ".bashrc";
        }
    }
    if (candidates.size() == 1)
    {
        return *home / candidates.front();
    }
    if (candidates.empty())
    {
        return *home / ".bashrc";
    }
    candidates.emplace_back("Cancel and specify --profile FILE");
    auto index = Ask(ctx, "Choose a Bash startup file in your home directory", candidates);
    if (index + 1 >= candidates.size())
    {
        throw Error(ExitCode::Usage, "no startup file selected");
    }
    return *home / candidates[index];
}

// Each row contains the command path, possible next words and switches taking values.
struct Row
{
    std::string path, words, values;
};

void Collect(std::vector<Row>& rows, const sdk::ArgSpec& spec, Row row)
{
    for (auto& arg : spec.Args())
    {
        if (arg.hidden)
        {
            continue;
        }
        auto add = [&](std::string word) {
            row.words += " " + word;
            if (arg.form == sdk::ArgDef::Form::Option)
            {
                row.values += " " + word;
            }
        };
        for (auto c : arg.shortNames)
        {
            add(std::string("-") + c);
        }
        for (auto& name : arg.longNames)
        {
            add("--" + name);
        }
    }
    Row current = row;
    for (auto& child : spec.Subcommands())
    {
        current.words += " " + child->Name();
        Collect(rows, *child, { row.path + "/" + child->Name(), row.words, row.values });
    }
    rows.push_back(current);
}

std::string Script(const Shell& shell, std::string_view nameOfShell)
{
    const bool bash = nameOfShell != "pwsh";
    std::vector<Row> rows;
    Row root{ "pash",
              "-h --help -V --version -u --user --home --config --password-stdin --password-fd -y --yes -v --verbose "
              "-q --quiet --plugin-dir --no-plugins --color",
              "-u --user --home --config --password-fd --plugin-dir --color" };
    for (auto cmd : shell.Registry().Commands())
    {
        if (cmd->hidden || (cmd->flags & sdk::CommandFlag::ReplOnly))
        {
            continue;
        }
        auto names = cmd->aliases;
        names.push_back(cmd->name);
        for (auto& name : names)
        {
            root.words += " " + name;
            Collect(rows, cmd->spec, { "pash/" + name, "-h --help", "" });
        }
    }
    rows.push_back(root);
    std::ostringstream out;
    out << (bash ? R"sh(_pash_complete() {
    local key=pash words values word i skip=0
    COMPREPLY=()
    for ((i=1; i<=COMP_CWORD; ++i)); do
        case "$key" in
)sh"
                 : R"ps(Register-ArgumentCompleter -Native -CommandName pash,pash.exe -ScriptBlock {
    param($wordToComplete, $commandAst, $cursorPosition)
    $rows = @{
)ps");
    for (auto& row : rows)
    {
        if ((row.path + row.words + row.values)
                .find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./- ") !=
            std::string::npos)
        {
            throw Error(ExitCode::Error, "unsupported character in completion metadata");
        }
        if (bash)
        {
            out << "            '" << row.path << "') words='" << row.words << "'; values='" << row.values << "' ;;\n";
        }
        else
        {
            out << "        '" << row.path << "' = @('" << row.words << "','" << row.values << "')\n";
        }
    }
    out << (bash ? R"sh(            *) return 0 ;;
        esac
        if ((i == COMP_CWORD)); then
            ((skip)) && return 0
            for word in $words; do
                [[ $word == "${COMP_WORDS[i]}"* ]] && COMPREPLY+=("$word")
            done
            return 0
        fi
        word=${COMP_WORDS[i]}
        if ((skip)); then skip=0; continue; fi
        case "$word" in
            --) return 0 ;;
            -*) [[ " $values " == *" $word "* ]] && skip=1 ;;
            *) [[ " $words " == *" $word "* ]] && key="$key/$word" ;;
        esac
    done
}
)sh"
                 : R"ps(    }
    $key = 'pash'
    $skip = $false
    foreach ($item in ($commandAst.CommandElements | Select-Object -Skip 1)) {
        if ($item.Extent.EndOffset -ge $cursorPosition) { break }
        if ($skip) { $skip = $false; continue }
        $word = $item.Extent.Text
        if ($word -eq '--') { return }
        if ($word.StartsWith('-')) {
            $skip = ($rows[$key][1] -split ' ') -ccontains $word
        } elseif ($rows.ContainsKey("$key/$word")) { $key = "$key/$word" }
    }
    if (!$skip) {
        foreach ($candidate in ($rows[$key][0] -split ' ')) {
            if ($candidate -and $candidate.StartsWith([string]$wordToComplete, [StringComparison]::Ordinal)) {
                [System.Management.Automation.CompletionResult]::new($candidate)
            }
        }
    }
}
)ps");
    if (nameOfShell == "zsh")
    {
        // Adapt the native completion context to the shared word scanner.
        out << R"zsh(
_pash_zsh_complete() {
    emulate -L zsh
    local -a COMP_WORDS COMPREPLY
    COMP_WORDS=("${words[@]}")
    local -i COMP_CWORD=$((CURRENT - 1))
    setopt localoptions ksharrays shwordsplit
    _pash_complete
    (( ${#COMPREPLY[@]} )) && compadd -- "${COMPREPLY[@]}"
}
if (( ! $+functions[compdef] )); then
    autoload -Uz compinit && compinit -i -D
fi
compdef _pash_zsh_complete pash
)zsh";
    }
    else if (bash)
    {
        out << "complete -F _pash_complete pash\n";
    }
    return out.str();
}

std::string Loader(const std::string& shell, const std::string& filename)
{
    if (shell == "pwsh")
    {
        return R"ps(& {
    $exe = Get-Command pash -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($exe) {
        $script = Join-Path ([IO.Path]::GetDirectoryName($exe.Source)) ')ps" +
               filename + R"ps('
        if (Test-Path -LiteralPath $script -PathType Leaf) { . $script }
    }
}
)ps";
    }
    const std::string lookup = shell == "bash" ? "type -P pash" : "whence -p pash";
    return "if _pash_completion=$(" + lookup +
           " 2>/dev/null); then\n"
           "    _pash_completion=\"${_pash_completion%/*}/" +
           filename +
           "\"\n"
           "    if [[ $_pash_completion == /* && -f $_pash_completion && -r $_pash_completion ]]; then source "
           "\"$_pash_completion\"; fi\n"
           "fi\nunset _pash_completion\n";
}

void InstallScript(const Shell& shell, const std::string& name, const std::string& filename, const fs::path& profile)
{
    auto exe = platform::FindProgram("pash");
    if (!exe || !fs::equivalent(*exe, platform::ExecutablePath()))
    {
        throw Error(ExitCode::Usage, "this installation of pash must be first on PATH",
                    "add its directory to PATH before loading completion");
    }
    auto file = exe->parent_path() / filename;
    const std::string header = "# Generated by pash completion setup\n";
    if (fs::is_symlink(file) || file == profile ||
        (fs::exists(file) &&
         (!Read(file).starts_with(header) || (fs::exists(profile) && fs::equivalent(file, profile)))))
    {
        throw Error(ExitCode::Error, "refusing to overwrite an unrelated completion file: " + filename);
    }
    auto script = header + Script(shell, name);
    if (Read(file) != script)
    {
        core::WriteFileAtomically(file, std::as_bytes(std::span(script.data(), script.size())));
    }
}

void Edit(fs::path file, const std::string& marker, const Shell& shell, const std::string& name, bool install)
{
    if (fs::is_symlink(file))
    {
        file = fs::canonical(file);
    }
    const auto original = Read(file);
    auto text = original;
    const auto start = "# >>>>> " + marker + " begin", end = "# <<<<< " + marker + " end";
    const std::string newline = text.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    auto pos = FindMarker(text, marker);
    if (pos != std::string::npos)
    {
        // Accept the former inline block on upgrade, but never guess at damaged boundaries.
        auto lineEnd = text.find('\n', pos);
        auto first = text.substr(pos, lineEnd - pos);
        if (first.ends_with('\r'))
        {
            first.pop_back();
        }
        const auto legacy = "# " + marker + " begin";
        auto closing = first == start ? end : "# " + marker + " end";
        auto last = text.find(closing, pos);
        if ((first != start && first != legacy && first != legacy + " joined") || lineEnd == std::string::npos ||
            last == std::string::npos || text[last - 1] != '\n' || FindMarker(text, marker, lineEnd) != last ||
            FindMarker(text, marker, last + closing.size()) != std::string::npos)
        {
            throw Error(ExitCode::Error, "malformed pash completion markers");
        }
        auto after = last + closing.size();
        if (after != text.size() && text.compare(after, newline.size(), newline) != 0)
        {
            throw Error(ExitCode::Error, "malformed pash completion ending");
        }
        text.erase(pos, after + newline.size() - pos);
    }
    else
    {
        if (!install)
        {
            return;
        }
        if (!text.empty() && text.back() != '\n')
        {
            text += newline;
        }
        pos = text.size();
    }
    const auto before = std::string_view(text).substr(0, pos);
    const bool separated = before == newline || before.ends_with(newline + newline);
    if (!install && separated && pos == text.size())
    {
        text.erase(pos - newline.size());
    }
    if (install)
    {
        auto filename = "pash.completion." + (name == "pwsh" ? std::string("ps1") : name);
        InstallScript(shell, name, filename, file);
        std::string block = separated ? "" : newline;
        block += start + newline;
        std::istringstream lines(Loader(name, filename));
        for (std::string line; std::getline(lines, line);)
        {
            block += line + newline;
        }
        text.insert(pos, block + end + newline);
    }
    if (!text.empty() && text.back() != '\n')
    {
        text += newline;
    }
    if (text == original)
    {
        return;
    }
    if (!file.parent_path().empty())
    {
        fs::create_directories(file.parent_path());
    }
    auto perms = fs::status(file).permissions();
    core::WriteFileAtomically(file, std::as_bytes(std::span(text.data(), text.size())));
#ifndef PASH_PLATFORM_WINDOWS
    if (perms != fs::perms::unknown)
    {
        fs::permissions(file, perms);
    }
#else
    (void)perms;
#endif
}
} // namespace

CompletionCommand::CompletionCommand()
    : BuiltinCommand("completion", category::Shell, "Manage Bash, Zsh or PowerShell completion", {}, sdk::Access::None,
                     sdk::CommandFlag::ModifiesFiles)
{
}

void CompletionCommand::Define(sdk::ArgSpec& spec) const
{
    spec.RequireSubcommand();
    for (auto* action :
         { &spec.Subcommand("setup", "Install or refresh completion"), &spec.Subcommand("unset", "Remove completion") })
    {
        action->Positional("shell", "Shell to configure (default: detect caller)").Choice({ "bash", "zsh", "pwsh" });
        action->Option("profile", "--profile", "Shell startup file").Kind(sdk::ValueKind::File);
    }
}

sdk::ExitCode CompletionCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    const bool install = args.Subcommand() == "setup";
    auto target = args.Get("shell");
    std::string name = target ? std::string(*target) : Caller();
    if (name.empty())
    {
        const std::vector<std::string> shells{ "bash", "zsh", "pwsh" };
        name = shells.at(Ask(ctx, "Choose a shell", shells));
    }
    const auto& shell = ContextImpl::From(ctx).GetShell();
    auto marker = "pash completion " + name;
    auto path = args.Get("profile");
    auto file = path ? fs::path(std::u8string(path->begin(), path->end())) : Profile(ctx, name, marker);
    file = fs::absolute(file);
    auto utf = file.u8string();
    auto display = console::EscapeControls(std::string(utf.begin(), utf.end()));
    if (!install && FindMarker(Read(file), marker) == std::string::npos)
    {
        Notice(ctx, "No " + name + " completion in " + display);
        return ExitCode::Ok;
    }
    if (!shell.Options().yes)
    {
        auto& io = ctx.GetConsole();
        auto question =
            (install ? "Install " : "Remove ") + name + " completion " + (install ? "in " : "from ") + display + "?";
        if (!io.ErrIsTerminal() || !io.GetTerminal())
        {
            throw Error(ExitCode::NeedsInteraction, question, "pass --yes before completion to confirm");
        }
        if (!console::Confirm(io, question, false))
        {
            throw Error(ExitCode::Error, "cancelled");
        }
    }
    Edit(file, marker, shell, name, install);
    Notice(ctx, std::string(install ? "Installed completion in " : "Removed completion from ") + display +
                    ". Start a new shell to apply.");
    return ExitCode::Ok;
}
} // namespace pash::shell::builtins
