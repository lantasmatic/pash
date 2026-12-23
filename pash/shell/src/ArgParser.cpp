#include "ArgParser.h"

#include "HelpFormatter.h"

#include <CLI/CLI.hpp>

#include <pash/console/Text.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <deque>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace pash::shell
{

namespace
{

using sdk::ArgDef;

/**
 * @brief Whether the parser is built to parse a command line or only to render help.
 * @details CLI11 assigns positionals greedily, or, with positionals_at_end(), treats everything after the first
 * positional as positional. Neither gives `mv SOURCE... GROUP` together with options after positionals, so for parsing
 * the shell collects every positional of a (sub)command through one catch-all and assigns them itself (Assign()). The
 * declared positionals are registered with CLI11 only to render help.
 */
enum class Mode
{
    Parse,
    Help,
};

/**
 * @brief Host-owned storage that CLI11 writes into, for one flag or option.
 */
struct Binding
{
    const ArgDef* def = nullptr;
    CLI::App* app = nullptr;
    std::int64_t occurrences = 0; ///< Flags.
    std::vector<std::string> values;
};

/**
 * @brief The positionals, or the rest, of one (sub)command, collected for the shell to assign.
 */
struct Collected
{
    const sdk::ArgSpec* spec = nullptr;
    CLI::App* app = nullptr;
    const ArgDef* rest = nullptr; ///< Set if the spec has the rest instead of positionals.
    std::vector<std::string> values;
};

/**
 * @brief Everything one parse needs. Storage lives in deques so CLI11 can keep pointers to it.
 */
struct Parser
{
    CLI::App app;
    std::deque<Binding> bindings;
    std::deque<Collected> collected;
};

std::string Switches(const ArgDef& def)
{
    std::string names;
    for (char c : def.shortNames)
    {
        names += (names.empty() ? "-" : ",-");
        names += c;
    }
    for (const std::string& name : def.longNames)
    {
        names += (names.empty() ? "--" : ",--");
        names += name;
    }
    return names;
}

int Expected(std::size_t count)
{
    if (count == sdk::kUnlimited || count >= static_cast<std::size_t>(CLI::detail::expected_max_vector_size))
    {
        return CLI::detail::expected_max_vector_size;
    }
    return static_cast<int>(count);
}

std::string ChoiceList(const ArgDef& def)
{
    std::string list;
    for (const std::string& choice : def.choices)
    {
        list += (list.empty() ? "" : ",") + choice;
    }
    return list;
}

/**
 * @brief Check one value against the declared type. Returns the problem, or empty if the value is fine.
 */
std::string CheckValue(const ArgDef& def, const std::string& input)
{
    if (def.type == sdk::ValueType::Integer)
    {
        std::int64_t value = 0;
        const char* last = input.data() + input.size();
        const auto [end, error] = std::from_chars(input.data(), last, value);
        if (input.empty() || error != std::errc() || end != last)
        {
            return "'" + input + "' is not an integer";
        }
        if (def.min && def.max && (value < *def.min || value > *def.max))
        {
            return "'" + input + "' is not between " + std::to_string(*def.min) + " and " + std::to_string(*def.max);
        }
        if (def.min && value < *def.min)
        {
            return "'" + input + "' is less than " + std::to_string(*def.min);
        }
        if (def.max && value > *def.max)
        {
            return "'" + input + "' is greater than " + std::to_string(*def.max);
        }
    }
    else if (def.type == sdk::ValueType::Choice)
    {
        for (const std::string& choice : def.choices)
        {
            if (choice == input)
            {
                return {};
            }
        }
        // Hidden choices are too many for one line; the command's help says where to see them.
        return def.choicesHidden ? "'" + input + "' is not a valid " + def.placeholder
                                 : "'" + input + "' is not one of " + ChoiceList(def);
    }
    return {};
}

/**
 * @brief The short description CLI11 appends to the placeholder in help, e.g. "N:1..9" or "STATE:{on,off}".
 */
std::string ValueDescription(const ArgDef& def)
{
    if (def.type == sdk::ValueType::Choice)
    {
        return def.choicesHidden ? std::string() : "{" + ChoiceList(def) + "}";
    }
    if (def.type == sdk::ValueType::Integer)
    {
        if (def.min && def.max)
        {
            return std::to_string(*def.min) + ".." + std::to_string(*def.max);
        }
        if (def.min)
        {
            return ">=" + std::to_string(*def.min);
        }
        if (def.max)
        {
            return "<=" + std::to_string(*def.max);
        }
    }
    return {};
}

void ApplyValueRules(CLI::Option* option, const ArgDef& def)
{
    option->type_name(def.placeholder);
    option->expected(Expected(def.minValues), Expected(def.maxValues));
    if (def.required)
    {
        option->required();
    }
    if (def.type != sdk::ValueType::String)
    {
        // The validator only lives as long as the App, which never outlives the spec.
        const ArgDef* checked = &def;
        option->check(CLI::Validator([checked](std::string& input) { return CheckValue(*checked, input); },
                                     ValueDescription(def)));
    }
    if (def.defaultValue)
    {
        option->default_str(*def.defaultValue); // shown in help; sdk::Arguments supplies the value itself
    }
    if (def.hidden)
    {
        option->group("");
    }
}

void Build(Parser& parser, CLI::App& app, const sdk::ArgSpec& spec, Mode mode)
{
    app.allow_windows_style_options(false);
    std::map<std::string, CLI::Option*, std::less<>> byName;
    Collected* collected = nullptr;

    for (const ArgDef& def : spec.Args())
    {
        CLI::Option* option = nullptr;
        switch (def.form)
        {
        case ArgDef::Form::Flag: {
            Binding& binding = parser.bindings.emplace_back();
            binding.def = &def;
            binding.app = &app;
            option = app.add_flag(Switches(def), binding.occurrences, def.help);
            option->disable_flag_override();
            // A counter starting at 0 is not a default worth showing, so clear CLI11's "0". CLI11 also
            // forces the callback of an integer flag, feeding it the default string when the flag is
            // absent; with "" that conversion fails wherever strtoll("") sets errno (macOS does,
            // glibc and MSVC do not). Without the forced callback an absent flag never reaches the
            // conversion and `occurrences` keeps its initial 0.
            option->default_str("")->force_callback(false);
            if (def.hidden)
            {
                option->group("");
            }
            break;
        }
        case ArgDef::Form::Option: {
            Binding& binding = parser.bindings.emplace_back();
            binding.def = &def;
            binding.app = &app;
            option = app.add_option(Switches(def), binding.values, def.help);
            ApplyValueRules(option, def);
            option->allow_extra_args(def.maxValues > 1);
            option->multi_option_policy(def.repeatable ? CLI::MultiOptionPolicy::TakeAll
                                                       : CLI::MultiOptionPolicy::Throw);
            break;
        }
        case ArgDef::Form::Positional:
            if (mode == Mode::Help)
            {
                // Bound to nothing: this App only renders help.
                option = app.add_option(def.name, def.help);
                ApplyValueRules(option, def);
            }
            else if (!collected)
            {
                collected = &parser.collected.emplace_back();
                collected->spec = &spec;
                collected->app = &app;
                // Not a valid ArgSpec name, so it never clashes with a declared argument.
                app.add_option("_positionals", collected->values)
                    ->expected(0, CLI::detail::expected_max_vector_size)
                    ->group("");
            }
            break;
        case ArgDef::Form::Rest:
            app.footer("Everything from the first argument that is not an option above is passed through unchanged.");
            if (mode == Mode::Help)
            {
                // CLI11 has no notion of the rest; shown as a positional that takes any number of values.
                option = app.add_option(def.name, def.help);
                option->type_name(def.placeholder);
                option->expected(def.required ? 1 : 0, CLI::detail::expected_max_vector_size);
                if (def.required)
                {
                    option->required();
                }
            }
            else
            {
                collected = &parser.collected.emplace_back();
                collected->spec = &spec;
                collected->app = &app;
                collected->rest = &def;
                app.prefix_command(true);
            }
            break;
        }
        if (option)
        {
            byName.emplace(def.name, option);
        }
    }

    // Exclusions refer to arguments of the same spec, so they are added once every option exists. Positionals are
    // assigned by the shell, so an exclusion that involves one is checked in Assign() instead.
    for (const ArgDef& def : spec.Args())
    {
        const auto self = byName.find(def.name);
        for (const std::string& target : def.excludes)
        {
            const auto other = byName.find(target);
            if (self != byName.end() && other != byName.end())
            {
                self->second->excludes(other->second);
            }
        }
    }

    if (!spec.Subcommands().empty())
    {
        if (spec.SubcommandRequired())
        {
            app.require_subcommand(1);
        }
        else
        {
            app.require_subcommand(0, 1);
        }
        for (const auto& sub : spec.Subcommands())
        {
            CLI::App* child = app.add_subcommand(sub->Name(), sub->Help());
            Build(parser, *child, *sub, mode);
        }
    }
}

constexpr std::size_t kHelpColumn = 34; // where descriptions start, as in CLI11's lists
constexpr std::size_t kHelpWidth = 58;  // how wide a description gets before it wraps

/**
 * @brief The settings a command reads, after its help: CLI11's footer would reflow them as a paragraph.
 */
std::string SettingsHelp(const sdk::ArgSpec& spec)
{
    if (spec.Settings().empty())
    {
        return {};
    }
    std::string text = "\nSETTINGS (.pash.conf; change them with 'config'):\n";
    for (const sdk::SettingDef& setting : spec.Settings())
    {
        std::string left = "  " + setting.key;
        if (!setting.defaultValue.empty())
        {
            left += " [" + setting.defaultValue + "]";
        }
        if (left.size() + 2 > kHelpColumn)
        {
            text += left + '\n';
            left.clear();
        }
        // Word-wrapped, each line in the description column.
        std::string_view rest = setting.help;
        do
        {
            std::size_t end = rest.size();
            if (end > kHelpWidth)
            {
                const std::size_t space = rest.rfind(' ', kHelpWidth);
                end = space == std::string_view::npos || space == 0 ? kHelpWidth : space;
            }
            text += left + std::string(kHelpColumn - left.size(), ' ') + std::string(rest.substr(0, end)) + '\n';
            left.clear();
            rest.remove_prefix(end);
            while (!rest.empty() && rest.front() == ' ')
            {
                rest.remove_prefix(1);
            }
        } while (!rest.empty());
    }
    return text;
}

std::unique_ptr<Parser> MakeParser(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary,
                                   Mode mode)
{
    auto parser = std::make_unique<Parser>();
    parser->app.name(std::string(program));
    parser->app.description(std::string(summary));
    // Wide enough for "-n,     --repeat N:1..9 [1]"; subcommands share the formatter.
    parser->app.formatter(std::make_shared<HelpFormatter>());
    parser->app.get_formatter()->column_width(kHelpColumn);
    Build(*parser, parser->app, spec, mode);
    return parser;
}

/**
 * @brief The subcommand path CLI11 selected, outermost first.
 */
std::vector<std::string> SelectedPath(const CLI::App& root)
{
    std::vector<std::string> path;
    const CLI::App* current = &root;
    while (true)
    {
        const CLI::App* selected = nullptr;
        for (const CLI::App* sub : current->get_subcommands())
        {
            if (sub->parsed())
            {
                selected = sub;
                break;
            }
        }
        if (!selected)
        {
            return path;
        }
        path.push_back(selected->get_name());
        current = selected;
    }
}

/**
 * @brief Assign collected positional values to the declared positionals, left to right.
 * @details Each positional takes as many values as it may while leaving enough for the required positionals after
 * it, so `mv a b c` gives SOURCE... a and b and GROUP c, and `set pw` gives the required FIELD pw rather than the
 * optional ENTRY. Every value is checked like an option value.
 * @return The usage error, or empty.
 */
std::string Assign(const sdk::ArgSpec& spec, std::vector<std::string>& values, sdk::Arguments& arguments, bool scoped)
{
    const std::vector<const ArgDef*> positionals = AssignedPositionals(spec, scoped);

    std::size_t next = 0;
    for (std::size_t i = 0; i < positionals.size(); ++i)
    {
        const ArgDef& def = *positionals[i];
        std::size_t reserved = 0;
        for (std::size_t j = i + 1; j < positionals.size(); ++j)
        {
            if (positionals[j]->required)
            {
                reserved += positionals[j]->minValues;
            }
        }

        const std::size_t available = values.size() - next;
        std::size_t take = available > reserved ? available - reserved : 0;
        take = std::min(take, def.maxValues);
        if (take < def.minValues)
        {
            if (def.required)
            {
                return def.placeholder + " is required";
            }
            take = 0;
        }

        for (std::size_t k = 0; k < take; ++k)
        {
            std::string& value = values[next + k];
            if (const std::string problem = CheckValue(def, value); !problem.empty())
            {
                return def.name + ": " + problem;
            }
            arguments.AddValue(def.name, std::move(value));
        }
        next += take;
    }

    if (next < values.size())
    {
        std::string extra;
        for (std::size_t k = next; k < values.size(); ++k)
        {
            extra += (extra.empty() ? "" : " ") + values[k];
        }
        return std::string("The following argument") + (values.size() - next > 1 ? "s were" : " was") +
               " not expected: " + extra;
    }

    // Exclusions that involve a positional.
    for (const ArgDef& def : spec.Args())
    {
        for (const std::string& target : def.excludes)
        {
            const ArgDef* other = spec.Find(target);
            const bool positional =
                def.form == ArgDef::Form::Positional || (other && other->form == ArgDef::Form::Positional);
            if (positional && arguments.Has(def.name) && arguments.Has(target))
            {
                return def.name + " excludes " + target;
            }
        }
    }
    return {};
}

/**
 * @brief "'push' is not a subcommand: ..." when a subcommand is required and a word stands where it goes. CLI11 only
 * says that one is required, which reads oddly after `git push`.
 */
std::optional<std::string> UnknownSubcommand(const sdk::ArgSpec& root, Parser& parser)
{
    const sdk::ArgSpec* spec = &root;
    CLI::App* app = &parser.app;
    for (const std::string& name : SelectedPath(parser.app))
    {
        spec = spec->FindSubcommand(name);
        app = app->get_subcommand(name);
        if (!spec || !app)
        {
            return std::nullopt;
        }
    }
    if (!spec->SubcommandRequired() || spec->Subcommands().empty())
    {
        return std::nullopt;
    }
    for (const std::string& word : app->remaining())
    {
        if (word.starts_with('-'))
        {
            continue;
        }
        std::string known;
        const auto& subcommands = spec->Subcommands();
        for (std::size_t i = 0; i < subcommands.size(); ++i)
        {
            known += (i == 0 ? "" : i + 1 == subcommands.size() ? " or " : ", ") + subcommands[i]->Name();
        }
        return "'" + console::EscapeControls(word) + "' is not a subcommand: choose " + known;
    }
    return std::nullopt;
}

} // namespace

std::vector<const sdk::ArgDef*> AssignedPositionals(const sdk::ArgSpec& spec, bool scoped)
{
    std::vector<const ArgDef*> positionals;
    for (const ArgDef& def : spec.Args())
    {
        if (def.form == ArgDef::Form::Positional)
        {
            positionals.push_back(&def);
        }
    }
    if (scoped && !positionals.empty() && positionals.front()->kind == sdk::ValueKind::Entry &&
        !positionals.front()->required)
    {
        positionals.erase(positionals.begin());
    }
    return positionals;
}

namespace
{

/**
 * @brief One parse. With `tail`, `args` ended at a `--`, and the tail is what followed it: the positional values of
 * the (sub)command the `--` was typed for.
 * @return Nothing if that command takes the rest instead: CLI11 handles `--` there, so the caller parses the whole
 * line.
 */
std::optional<ParseResult> ParseOnce(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary,
                                     const std::vector<std::string>& args, ParseOptions options,
                                     const std::vector<std::string>* tail)
{
    std::unique_ptr<Parser> parser = MakeParser(spec, program, summary, Mode::Parse);
    ParseResult result;
    try
    {
        // CLI11's vector overload consumes arguments from the back, so it gets a reversed copy.
        std::vector<std::string> reversed(args.rbegin(), args.rend());
        parser->app.parse(reversed);
    }
    catch (const CLI::ParseError& e)
    {
        if (e.get_exit_code() == 0)
        {
            // `--help` (of the selected subcommand). Rendered by a help-mode parser, which lists the positionals.
            const std::vector<std::string> path = SelectedPath(parser->app);
            std::unique_ptr<Parser> help = MakeParser(spec, program, summary, Mode::Help);
            CLI::App* selected = &help->app;
            std::string name(program);
            for (const std::string& sub : path)
            {
                selected = selected->get_subcommand(sub);
                name += " " + sub;
            }
            result.status = ParseResult::Status::Help;
            result.text = selected->help(selected == &help->app ? std::string() : name.substr(0, name.rfind(' ')));
            if (selected == &help->app)
            {
                result.text += SettingsHelp(spec);
            }
        }
        else
        {
            result.status = ParseResult::Status::Error;
            result.text = UnknownSubcommand(spec, *parser).value_or(e.what());
        }
        return result;
    }

    // Only the root and the selected subcommands were parsed; everything else is empty.
    auto parsed = [&](const CLI::App* app) { return app == &parser->app || app->parsed(); };

    if (tail)
    {
        const CLI::App* deepest = &parser->app;
        for (const std::string& name : SelectedPath(parser->app))
        {
            deepest = deepest->get_subcommand(name);
        }
        const auto owner = std::find_if(parser->collected.begin(), parser->collected.end(),
                                        [&](const Collected& c) { return c.app == deepest; });
        if (owner != parser->collected.end() && owner->rest)
        {
            return std::nullopt;
        }
        if (owner != parser->collected.end())
        {
            owner->values.insert(owner->values.end(), tail->begin(), tail->end());
        }
        else if (!tail->empty())
        {
            std::string extra;
            for (const std::string& value : *tail)
            {
                extra += (extra.empty() ? "" : " ") + value;
            }
            result.status = ParseResult::Status::Error;
            result.text = std::string("The following argument") + (tail->size() > 1 ? "s were" : " was") +
                          " not expected: " + extra;
            return result;
        }
    }

    result.arguments = sdk::Arguments(spec, SelectedPath(parser->app));
    for (Binding& binding : parser->bindings)
    {
        if (!parsed(binding.app))
        {
            continue;
        }
        const ArgDef& def = *binding.def;
        if (def.form == ArgDef::Form::Flag)
        {
            for (std::int64_t i = 0; i < binding.occurrences; ++i)
            {
                result.arguments.AddOccurrence(def.name);
            }
        }
        else
        {
            for (std::string& value : binding.values)
            {
                result.arguments.AddValue(def.name, std::move(value));
            }
        }
    }

    for (Collected& collected : parser->collected)
    {
        if (!parsed(collected.app))
        {
            continue;
        }
        if (collected.rest)
        {
            for (std::string& value : collected.app->remaining())
            {
                result.arguments.AddValue(collected.rest->name, std::move(value));
            }
            if (collected.rest->required && result.arguments.Count(collected.rest->name) == 0)
            {
                result.status = ParseResult::Status::Error;
                result.text = collected.rest->placeholder + " is required";
                return result;
            }
        }
        else if (std::string problem = Assign(*collected.spec, collected.values, result.arguments, options.scoped);
                 !problem.empty())
        {
            result.status = ParseResult::Status::Error;
            result.text = std::move(problem);
            return result;
        }
    }

    result.status = ParseResult::Status::Ok;
    return result;
}

} // namespace

ParseResult Parse(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary,
                  const std::vector<std::string>& args, ParseOptions options)
{
    // CLI11 gives a `--` back to the parent command when the subcommand's positionals are all optional, and what
    // follows then lands on the root (`git init -- -x`). So the line is parsed up to the first `--`, and what follows
    // goes to the command it was typed for.
    if (const auto mark = std::find(args.begin(), args.end(), "--"); mark != args.end())
    {
        const std::vector<std::string> head(args.begin(), mark);
        const std::vector<std::string> tail(std::next(mark), args.end());
        if (std::optional<ParseResult> result = ParseOnce(spec, program, summary, head, options, &tail))
        {
            return std::move(*result);
        }
    }
    return *ParseOnce(spec, program, summary, args, options, nullptr);
}

std::string Help(const sdk::ArgSpec& spec, std::string_view program, std::string_view summary)
{
    return MakeParser(spec, program, summary, Mode::Help)->app.help() + SettingsHelp(spec);
}

} // namespace pash::shell
