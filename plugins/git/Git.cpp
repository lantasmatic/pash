#include "Git.h"

#include <pash/console/Console.h>
#include <pash/console/Terminal.h>
#include <pash/console/Text.h>

#include <algorithm>
#include <utility>

namespace pash::plugins::git
{

namespace
{

#ifdef PASH_PLATFORM_WINDOWS
constexpr const char* kNullDevice = "NUL";
#else
constexpr const char* kNullDevice = "/dev/null";
#endif

/**
 * @brief Variables git must not see: those that point it at another repository, index, object store or configuration
 * (what `git rev-parse --local-env-vars` lists, and the namespace), which a parent git such as an alias or a hook may
 * have set; and those that would name someone else in the commits.
 */
const std::vector<std::string>& IgnoredVariables()
{
    static const std::vector<std::string> kVariables = {
        "EMAIL",
        "GIT_ALTERNATE_OBJECT_DIRECTORIES",
        "GIT_AUTHOR_EMAIL",
        "GIT_AUTHOR_NAME",
        "GIT_COMMITTER_EMAIL",
        "GIT_COMMITTER_NAME",
        "GIT_COMMON_DIR",
        "GIT_CONFIG",
        "GIT_CONFIG_COUNT",
        "GIT_CONFIG_PARAMETERS",
        "GIT_DIR",
        "GIT_GRAFT_FILE",
        "GIT_IMPLICIT_WORK_TREE",
        "GIT_INDEX_FILE",
        "GIT_NAMESPACE",
        "GIT_NO_REPLACE_OBJECTS",
        "GIT_OBJECT_DIRECTORY",
        "GIT_PREFIX",
        "GIT_REPLACE_REF_BASE",
        "GIT_SHALLOW_FILE",
        "GIT_WORK_TREE",
    };
    return kVariables;
}

bool IsRelativePath(std::string_view program)
{
#ifdef PASH_PLATFORM_WINDOWS
    const bool hasDirectory =
        program.find_first_of("/\\") != std::string_view::npos || (program.size() >= 2 && program[1] == ':');
#else
    const bool hasDirectory = program.find('/') != std::string_view::npos;
#endif
    const std::u8string text(program.begin(), program.end());
    return hasDirectory && !std::filesystem::path(text).is_absolute();
}

/// "git push": the subcommand, after any `-c NAME=VALUE` before it.
std::string Verb(const Call& call)
{
    for (std::size_t i = 0; i < call.args.size(); ++i)
    {
        if (call.args[i] == "-c")
        {
            ++i;
        }
        else if (!call.args[i].starts_with('-'))
        {
            return "git " + call.args[i];
        }
    }
    return "git";
}

} // namespace

Identity CommitIdentity(sdk::Context& ctx, std::string_view profile)
{
    std::string device = ctx.GetServices().DeviceName();
    for (char& c : device)
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                           c == '_' || c == '.';
        if (!plain)
        {
            c = '-';
        }
    }
    return { std::string(profile), "pash@" + (device.empty() ? std::string("localhost") : device) };
}

std::string PathText(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return { text.begin(), text.end() };
}

std::string CheckProgram(std::string_view value)
{
    if (value.empty())
    {
        return "must name the git program";
    }
    if (IsRelativePath(value))
    {
        return "must be a name to look up in PATH, or an absolute path";
    }
    return {};
}

Git::Git(sdk::Context& ctx, std::filesystem::path directory, Scope scope, std::optional<Identity> identity)
    : _ctx(ctx), _directory(std::move(directory)), _scope(scope), _identity(std::move(identity))
{
    const std::string program = ctx.Setting(kProgramSetting).value_or("git");
    const std::optional<std::filesystem::path> found = ctx.GetServices().FindProgram(program);
    if (!found)
    {
        const std::string shown = console::EscapeControls(program);
        throw sdk::Error(sdk::ExitCode::Error,
                         program == "git" ? "git is not installed, or not in PATH"
                                          : "cannot find the git program '" + shown + "' (git.program in .pash.conf)",
                         "install git, or give its path: config git.program PATH");
    }
    _program = PathText(*found);
}

bool Git::Quiet() const noexcept
{
    return !console::IsTty(console::Stream::Err);
}

std::vector<std::string> Git::Arguments(const Call& call) const
{
    std::vector<std::string> argv = { _program, "--no-pager" };
    if (call.readOnly)
    {
        argv.emplace_back("--no-optional-locks");
    }
    for (const std::string& setting : {
             std::string("core.hooksPath=") + kNullDevice,
             std::string("core.fsmonitor=false"),
             std::string("core.symlinks=false"),
             std::string("core.autocrlf=false"),
             std::string("protocol.ext.allow=never"),
             std::string("submodule.recurse=false"),
             std::string("gc.autoDetach=false"),
             std::string("maintenance.autoDetach=false"),
         })
    {
        argv.emplace_back("-c");
        argv.push_back(setting);
    }
    if (_identity)
    {
        // On the command line, these beat every configuration file.
        argv.insert(argv.end(), { "-c", "user.name=" + _identity->name, "-c", "user.email=" + _identity->email });
    }
    argv.emplace_back("-C");
    argv.push_back(PathText(_directory));
    argv.insert(argv.end(), call.args.begin(), call.args.end());
    return argv;
}

sdk::ProcessResult Git::Try(const Call& call)
{
    sdk::ProcessSpec spec;
    spec.argv = Arguments(call);
    spec.unsetEnvironment = IgnoredVariables();
    if (_scope == Scope::Repository)
    {
        spec.environment = { { "GIT_DIR", PathText(_directory / ".git") }, { "GIT_WORK_TREE", PathText(_directory) } };
    }
    if (!_ctx.GetConsole().GetTerminal())
    {
        // Nobody could answer: fail at once rather than wait for a password.
        spec.environment.emplace_back("GIT_TERMINAL_PROMPT", "0");
        spec.environment.emplace_back("GCM_INTERACTIVE", "never");
    }
    spec.stdoutMode = call.out;
    spec.stderrMode = call.err;
    spec.maxOutput = call.maxOutput;
    sdk::ProcessResult result = _ctx.GetServices().RunProcess(spec);
    if (result.interrupted)
    {
        throw sdk::Error(sdk::ExitCode::Interrupted, Verb(call) + " was interrupted");
    }
    return result;
}

std::string Git::Run(const Call& call)
{
    sdk::ProcessResult result = Try(call);
    if (result.exitCode != 0)
    {
        throw sdk::Error(sdk::ExitCode::Error, Verb(call) + " failed");
    }
    if (result.outputTruncated)
    {
        throw sdk::Error(sdk::ExitCode::Error, Verb(call) + " printed more than pash expects");
    }
    return std::move(result.output);
}

std::string Git::Query(std::vector<std::string> args)
{
    std::string output = Run({ .args = std::move(args), .readOnly = true });
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
    {
        output.pop_back();
    }
    return output;
}

bool Git::Holds(std::vector<std::string> args)
{
    return Try({ .args = std::move(args),
                 .out = sdk::ProcessStream::Null,
                 .err = sdk::ProcessStream::Null,
                 .readOnly = true })
               .exitCode == 0;
}

} // namespace pash::plugins::git
