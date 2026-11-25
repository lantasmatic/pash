// generate: random passwords from the operating system's random source (ARCHITECTURE.md §12.2).

#include <pash/algo/Random.h>
#include <pash/algo/SecureString.h>
#include <pash/algo/Wipe.h>
#include <pash/console/Style.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace pash;

constexpr std::string_view kUpper = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view kLower = "abcdefghijklmnopqrstuvwxyz";
constexpr std::string_view kDigits = "0123456789";
// Printable ASCII punctuation, without the quotes, the backslash and the backquote that trip up shells and
// configuration files when a password is pasted into one.
constexpr std::string_view kSymbols = "!#$%&()*+,-./:;<=>?@[]^_{|}~";
// Characters that are easy to mistake for one another, in some fonts.
constexpr std::string_view kAmbiguous = "0Oo1lI|";

/**
 * @brief A password of `length` characters drawn uniformly from the classes, holding at least one of each.
 * @details Every character is a byte from the random source, kept only below the largest multiple of the alphabet's
 * size, so there is no modulo bias. A password that misses a class is drawn again as a whole, which keeps the
 * result uniform among those that hold every class.
 */
algo::SecureString Generate(std::size_t length, const std::vector<std::string>& classes)
{
    std::string alphabet;
    for (const std::string& characters : classes)
    {
        alphabet += characters;
    }
    const std::size_t limit = 256 - 256 % alphabet.size();

    algo::SecureString password;
    std::array<std::byte, 64> random{};
    for (;;)
    {
        password.Clear();
        while (password.Size() < length)
        {
            algo::RandomBytes(random);
            for (const std::byte b : random)
            {
                const auto value = static_cast<std::size_t>(b);
                if (value < limit && password.Size() < length)
                {
                    password.Append(alphabet[value % alphabet.size()]);
                }
            }
        }
        const std::string_view text = password.View();
        const bool complete = std::all_of(classes.begin(), classes.end(), [&](const std::string& characters) {
            return text.find_first_of(characters) != std::string_view::npos;
        });
        if (complete)
        {
            algo::SecureWipe(random);
            return password;
        }
    }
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
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        std::vector<std::string> classes;
        const auto add = [&](std::string_view characters, const char* off) {
            if (args.Flag(off))
            {
                return;
            }
            std::string kept;
            for (const char c : characters)
            {
                if (!args.Flag("no-ambiguous") || kAmbiguous.find(c) == std::string_view::npos)
                {
                    kept += c;
                }
            }
            classes.push_back(std::move(kept));
        };
        add(kUpper, "no-upper");
        add(kLower, "no-lower");
        add(kDigits, "no-digits");
        add(kSymbols, "no-symbols");
        if (classes.empty())
        {
            throw sdk::Error(sdk::ExitCode::Usage, "no characters are left to choose from",
                             "leave out one of --no-upper, --no-lower, --no-digits and --no-symbols");
        }
        const auto length = static_cast<std::size_t>(args.Integer("length"));
        if (length < classes.size())
        {
            throw sdk::Error(sdk::ExitCode::Usage,
                             std::to_string(length) + " characters cannot hold one of each of the " +
                                 std::to_string(classes.size()) + " kinds",
                             "give a longer --length");
        }

        console::Console& console = ctx.GetConsole();
        if (args.Flag("copy"))
        {
            const algo::SecureString password = Generate(length, classes);
            const sdk::ClipboardResult result = ctx.GetServices().GetClipboard().Copy(password.View());
            console.Err() << console::Styled{ "pash:", console::styles::Hint } << " copied a new password of " << length
                          << " characters"
                          << (result.autoClear
                                  ? "; the clipboard is cleared in " + std::to_string(result.clearAfter.count()) + " s"
                                  : "; the clipboard will not be cleared automatically")
                          << '\n';
            return sdk::ExitCode::Ok;
        }
        std::vector<algo::SecureString> passwords;
        std::vector<std::string_view> views;
        for (std::int64_t i = 0; i < args.Integer("count"); ++i)
        {
            passwords.push_back(Generate(length, classes));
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
        .summary = "Generate random passwords; the first ten are $0 to $9, to copy with 'clip -r N'",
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
