// generate: random passwords from the operating system's random source (ARCHITECTURE.md §12.2).

#include <pash/algo/Password.h>
#include <pash/algo/SecureString.h>
#include <pash/console/Style.h>
#include <pash/console/Text.h>
#include <pash/sdk/sdk.h>

#include <cstddef>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

using namespace pash;

/**
 * @brief The entry and field of `--set [ENTRY] FIELD`: with one value, the entry is the scope's.
 */
std::pair<core::VaultPath, std::string> SetTarget(sdk::Context& ctx, const std::vector<std::string>& values)
{
    sdk::Session& session = ctx.GetSession();
    if (values.size() == 2)
    {
        return { session.Resolve(values[0]), values[1] };
    }
    if (const auto scope = session.Scope())
    {
        return { *scope, values[0] };
    }
    throw sdk::Error(sdk::ExitCode::Usage, "--set needs an ENTRY and a FIELD",
                     "e.g. generate --set /work/github password");
}

/**
 * @brief Store a password in a field, creating the entry if it is missing; its group must exist.
 * @return The field's name, also when it was given by its position.
 */
std::string Store(sdk::Context& ctx, const core::VaultPath& path, const std::string& field,
                  const algo::SecureString& password)
{
    core::Vault& vault = ctx.EditVault();
    if (!vault.Find(path))
    {
        try
        {
            vault.CreateEntry(path, false);
        }
        catch (const core::NotFound& e)
        {
            throw sdk::Error(sdk::ExitCode::Error, e.what(), "create the groups above it with 'mkdir -p'");
        }
    }
    vault.SetField(path, field, std::string(password.View()), true);
    return vault.GetEntry(path).GetField(field).name;
}

class GenerateCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Option("length", "-l,--length", "Characters in each password")
            .Integer(4, 1024)
            .Default("20")
            .Placeholder("N");
        spec.Option("count", "-n,--count", "How many passwords").Integer(1, 100).Default("1").Placeholder("N");
        spec.Flag("no-upper", "--no-upper", "No capital letters");
        spec.Flag("no-lower", "--no-lower", "No small letters");
        spec.Flag("no-digits", "--no-digits", "No digits");
        spec.Flag("no-symbols", "--no-symbols", "No symbols");
        spec.Flag("no-ambiguous", "--no-ambiguous", "Leave out characters that look alike: 0 O o 1 l I |");
        spec.Flag("copy", "-c,--copy", "Copy the password to the clipboard rather than show it").Excludes("count");
        spec.Option("set", "--set",
                    "Store the password in FIELD of ENTRY rather than show it, marked sensitive; a missing entry is "
                    "created. In a nested shell, ENTRY is its entry")
            .Values(1, 2)
            .Kind(sdk::ValueKind::Entry)
            .Placeholder("[ENTRY] FIELD")
            .Excludes("count");
    }

    sdk::Access Required(const sdk::Arguments& args) const override
    {
        return args.Has("set") ? sdk::Access::Write : sdk::Access::None;
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        algo::PasswordPolicy policy;
        policy.length = static_cast<std::size_t>(args.Integer("length"));
        policy.upper = !args.Flag("no-upper");
        policy.lower = !args.Flag("no-lower");
        policy.digits = !args.Flag("no-digits");
        policy.symbols = !args.Flag("no-symbols");
        policy.ambiguous = !args.Flag("no-ambiguous");
        const std::size_t kinds = algo::PasswordClasses(policy).size();
        if (kinds == 0)
        {
            throw sdk::Error(sdk::ExitCode::Usage, "no characters are left to choose from",
                             "leave out one of --no-upper, --no-lower, --no-digits and --no-symbols");
        }
        if (policy.length < kinds)
        {
            throw sdk::Error(sdk::ExitCode::Usage,
                             std::to_string(policy.length) + " characters cannot hold one of each of the " +
                                 std::to_string(kinds) + " kinds",
                             "give a longer --length");
        }

        console::Console& console = ctx.GetConsole();
        if (args.Has("set") || args.Flag("copy"))
        {
            const algo::SecureString password = algo::GeneratePassword(policy);
            std::string what = "a new password of " + std::to_string(policy.length) + " characters";
            if (args.Has("set"))
            {
                const auto [path, field] = SetTarget(ctx, args.All("set"));
                const std::string name = Store(ctx, path, field, password);
                console.Err() << console::Styled{ "pash:", console::styles::Hint } << " stored " << what << " as '"
                              << console::EscapeControls(name) << "' of " << console::EscapeControls(path.ToString())
                              << '\n';
                what = "it";
            }
            if (args.Flag("copy"))
            {
                const sdk::ClipboardResult result = ctx.GetServices().GetClipboard().Copy(password.View());
                console.Err() << console::Styled{ "pash:", console::styles::Hint } << " copied " << what
                              << (result.autoClear ? "; the clipboard is cleared in " +
                                                         std::to_string(result.clearAfter.count()) + " s"
                                                   : "; the clipboard will not be cleared automatically")
                              << '\n';
            }
            return sdk::ExitCode::Ok;
        }
        std::vector<algo::SecureString> passwords;
        std::vector<std::string_view> views;
        for (std::int64_t i = 0; i < args.Integer("count"); ++i)
        {
            passwords.push_back(algo::GeneratePassword(policy));
        }
        for (const algo::SecureString& password : passwords)
        {
            views.push_back(password.View());
        }
        // The first ten become $0 to $9, to pick one with 'clip -r N'.
        sdk::ui::PrintValues(ctx, views);
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "generate",
        .summary = "Generate random passwords, shown, copied or stored in a field; the first ten shown are $0 to $9",
        .category = std::string(sdk::category::Secrets),
        .aliases = { "gen" },
        .access = sdk::Access::None,
        .flags = sdk::CommandFlag::EntryScoped,
    };
};

class GeneratePlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "generate", PASH_VERSION, "Generate random passwords" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    GenerateCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(GeneratePlugin)
