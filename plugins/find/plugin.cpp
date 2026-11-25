// find: search a group for names, and optionally fields (ARCHITECTURE.md §12.2).

#include <pash/console/Text.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace pash;

std::string Lower(std::string_view text)
{
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return lower;
}

using Matcher = std::function<bool(std::string_view text)>;

/**
 * @brief Matches PATTERN as text, ignoring ASCII case, or as an ECMAScript regular expression.
 */
Matcher MakeMatcher(const std::string& pattern, bool regex)
{
    if (!regex)
    {
        return
            [needle = Lower(pattern)](std::string_view text) { return Lower(text).find(needle) != std::string::npos; };
    }
    try
    {
        auto expression =
            std::make_shared<std::regex>(pattern, std::regex::ECMAScript | std::regex::icase | std::regex::nosubs);
        return [expression](std::string_view text) { return std::regex_search(text.begin(), text.end(), *expression); };
    }
    catch (const std::regex_error& e)
    {
        throw sdk::Error(sdk::ExitCode::Usage,
                         "'" + console::EscapeControls(pattern) + "' is not a regular expression: " + e.what());
    }
}

bool Matches(const core::Node& node, const Matcher& match, bool fields)
{
    if (match(node.Name()))
    {
        return true;
    }
    const core::Entry* entry = node.AsEntry();
    if (!fields || !entry)
    {
        return false;
    }
    // Sensitive values never: find must not tell, one guess at a time, what a password is. The note is never
    // sensitive.
    return std::any_of(entry->Fields().begin(), entry->Fields().end(),
                       [&](const core::Field& field) {
                           return match(field.name) || (!field.sensitive && match(field.value));
                       }) ||
           (!entry->Note().empty() && match(entry->Note()));
}

class FindCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("group", "Group to search (default: the current one)").Kind(sdk::ValueKind::Group);
        spec.Positional("pattern", "What to look for in names, in any case").Required().Placeholder("PATTERN");
        spec.Flag("regex", "-r,--regex", "PATTERN is a regular expression (ECMAScript), still in any case");
        spec.Flag("all", "-a,--all", "Also look in field names, in values that are not sensitive, and in notes");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        const sdk::Session& session = ctx.GetSession();
        const auto given = args.Get("group");
        const core::VaultPath from = given ? session.Resolve(*given) : session.Cwd();
        const core::Vault& vault = ctx.GetVault();
        (void)vault.GetGroup(from);

        const std::string pattern(*args.Get("pattern"));
        const Matcher match = MakeMatcher(pattern, args.Flag("regex"));
        const bool fields = args.Flag("all");
        std::vector<const core::Node*> found;
        vault.Walk(from, [&](const core::Node& node, std::size_t depth) {
            if (depth > 0 && Matches(node, match, fields))
            {
                found.push_back(&node);
            }
            return core::WalkAction::Continue;
        });

        if (found.empty())
        {
            throw sdk::Error(sdk::ExitCode::Error, "nothing matches '" + console::EscapeControls(pattern) + "'");
        }
        sdk::ui::PrintResults(ctx, found, { .onePerLine = true, .fullPaths = true });
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "find",
        .summary = "Search for groups and entries by name; the first ten are $0 to $9",
        .category = std::string(sdk::category::Navigation),
        .aliases = { "f" },
        .access = sdk::Access::Read,
        .flags = sdk::CommandFlag::None,
    };
};

class FindPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "find", PASH_VERSION, "Search for groups and entries" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    FindCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(FindPlugin)
