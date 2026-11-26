// A well-behaved plugin. `test-echo` exercises positionals, flags, a checked integer option, aliases and
// Command::Required(); `test-kv` exercises subcommands; `test-run` runs a program through Services::RunProcess().

#include <pash/sdk/sdk.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ostream>
#include <string>

namespace
{

using namespace pash;

// ---------- test-echo

void DefineEcho(sdk::ArgSpec& spec)
{
    spec.Positional("words", "Words to print").Many();
    spec.Flag("upper", "--upper", "Print in upper case");
    spec.Flag("write", "--write", "Pretend to need write access");
    spec.Option("repeat", "-n,--repeat", "Print the words this many times, on one line")
        .Integer(1, 9)
        .Default("1")
        .Placeholder("N");
}

sdk::ExitCode Echo(sdk::Context& ctx, const sdk::Arguments& args)
{
    std::string words;
    for (const std::string& word : args.All("words"))
    {
        if (!words.empty())
        {
            words += ' ';
        }
        words += word;
    }

    std::string line;
    for (std::int64_t i = 0; i < args.Integer("repeat"); ++i)
    {
        if (i > 0)
        {
            line += ' ';
        }
        line += words;
    }
    if (args.Flag("upper"))
    {
        std::transform(line.begin(), line.end(), line.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    }
    ctx.GetConsole().Out() << line << '\n';
    return sdk::ExitCode::Ok;
}

sdk::Access EchoAccess(const sdk::Arguments& args)
{
    return args.Flag("write") ? sdk::Access::Write : sdk::Access::None;
}

// ---------- test-kv

void DefineKv(sdk::ArgSpec& spec)
{
    spec.RequireSubcommand();

    sdk::ArgSpec& get = spec.Subcommand("get", "Print a key");
    get.Positional("key", "Key to print").Required();

    sdk::ArgSpec& set = spec.Subcommand("set", "Print a key and its value");
    set.Positional("key", "Key to set").Required();
    set.Positional("value", "New value").Required();
    set.Flag("force", "-f,--force", "Overwrite");
}

sdk::ExitCode Kv(sdk::Context& ctx, const sdk::Arguments& args)
{
    std::ostream& out = ctx.GetConsole().Out();
    if (args.Subcommand() == "get")
    {
        out << "get " << *args.Get("key") << '\n';
    }
    else
    {
        out << "set " << *args.Get("key") << '=' << *args.Get("value") << (args.Flag("force") ? " (forced)" : "")
            << '\n';
    }
    return sdk::ExitCode::Ok;
}

// ---------- test-run

void DefineRun(sdk::ArgSpec& spec)
{
    spec.Flag("capture", "--capture", "Capture the program's output, then print it in brackets");
    spec.Rest("command", "The program and its arguments").Required();
}

sdk::ExitCode RunProgram(sdk::Context& ctx, const sdk::Arguments& args)
{
    sdk::ProcessSpec spec;
    spec.argv = args.All("command");
    spec.stdoutMode = args.Flag("capture") ? sdk::ProcessStream::Capture : sdk::ProcessStream::Inherit;
    const sdk::ProcessResult result = ctx.GetServices().RunProcess(spec);
    std::ostream& out = ctx.GetConsole().Out();
    if (args.Flag("capture"))
    {
        out << '[' << result.output << "]\n";
    }
    if (result.interrupted)
    {
        out << "interrupted\n";
        return sdk::ExitCode::Interrupted;
    }
    out << "exit " << result.exitCode << '\n';
    return result.exitCode == 0 ? sdk::ExitCode::Ok : sdk::ExitCode::Error;
}

class GoodPlugin final : public sdk::Plugin
{
public:
    GoodPlugin()
        : _echo(
              {
                  .name = "test-echo",
                  .summary = "Print the arguments (test plugin)",
                  .category = "Testing",
                  .aliases = { "te" },
              },
              &DefineEcho, &Echo, &EchoAccess),
          _kv(
              {
                  .name = "test-kv",
                  .summary = "Get or set a key (test plugin)",
                  .category = "Testing",
                  .aliases = {},
              },
              &DefineKv, &Kv),
          _run(
              {
                  .name = "test-run",
                  .summary = "Run a program (test plugin)",
                  .category = "Testing",
                  .aliases = {},
              },
              &DefineRun, &RunProgram)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-good", "1.0.0", "Test plugin that works" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_echo);
        registrar.Add(_kv);
        registrar.Add(_run);
    }

private:
    sdk::SimpleCommand _echo;
    sdk::SimpleCommand _kv;
    sdk::SimpleCommand _run;
};

} // namespace

PASH_EXPORT_PLUGIN(GoodPlugin)
