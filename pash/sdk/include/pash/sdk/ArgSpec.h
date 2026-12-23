/**
 * @file ArgSpec.h
 * @brief How a command declares its arguments (ARCHITECTURE.md §9.9).
 */

#pragma once

#include "pash/sdk/Export.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::sdk
{

/**
 * @brief How the host checks a value before Command::Required() and Command::Run() see it.
 */
enum class ValueType : std::uint8_t
{
    String,  ///< Any text.
    Integer, ///< A decimal 64-bit integer, optionally within a range.
    Choice,  ///< One of a fixed list of words.
};

/**
 * @brief What a value names. Drives completion and the default placeholder shown in help.
 */
enum class ValueKind : std::uint8_t
{
    Text,    ///< Free text; the placeholder is the argument name in upper case.
    Command, ///< A command name (COMMAND).
    Group,   ///< A vault group (GROUP).
    Entry,   ///< A vault entry (ENTRY).
    Path,    ///< A vault group or entry (PATH).
    Field,   ///< A field name, or its position from 0 (FIELD).
    Profile, ///< A profile name (PROFILE).
    File,    ///< A file on disk (FILE).
    Setting, ///< A key of .pash.conf: pash's own, or a setting a command declares (KEY).
};

/**
 * @brief No upper bound on the number of values.
 */
inline constexpr std::size_t kUnlimited = std::numeric_limits<std::size_t>::max();

/**
 * @brief One declared argument: a flag, an option, a positional or the pass-through rest. Plain data.
 */
struct ArgDef
{
    enum class Form : std::uint8_t
    {
        Flag,       ///< A switch without a value, counted (`-v -v`).
        Option,     ///< A switch with values (`-n 5`, `--count=5`).
        Positional, ///< A value identified by its position.
        Rest,       ///< Everything from the first positional or unknown option on, untouched.
    };

    Form form = Form::Flag;
    std::string name;                        ///< Key in Arguments: `[a-z0-9][a-z0-9-]*`.
    std::vector<char> shortNames;            ///< 'n' for `-n`.
    std::vector<std::string> longNames;      ///< "count" for `--count`.
    std::string help;                        ///< One line for the help text.
    std::string placeholder;                 ///< Shown in help, e.g. ENTRY. Empty for flags.
    ValueType type = ValueType::String;      ///< Checked by the host.
    ValueKind kind = ValueKind::Text;        ///< Used for completion.
    std::vector<std::string> choices;        ///< For ValueType::Choice.
    bool choicesHidden = false;              ///< Help shows the placeholder only: too many choices to list.
    std::optional<std::int64_t> min;         ///< For ValueType::Integer.
    std::optional<std::int64_t> max;         ///< For ValueType::Integer.
    std::size_t minValues = 1;               ///< Values per occurrence (options) or in total (positionals).
    std::size_t maxValues = 1;               ///< Upper bound of the above; kUnlimited for no bound.
    bool required = false;                   ///< Must be given (options, positionals and the rest).
    bool repeatable = false;                 ///< An option may be given more than once; values accumulate.
    bool hidden = false;                     ///< Accepted, but not shown in help.
    std::optional<std::string> defaultValue; ///< Used when the argument is not given.
    std::vector<std::string> excludes;       ///< Names of arguments of the same spec that may not be combined with it.
};

/**
 * @brief Checks a value of a setting before `config` writes it to .pash.conf (sdk::check has the usual ones).
 * @return What is wrong with the value, worded to follow the key ("must be true or false"), or empty if it is fine.
 */
using SettingCheck = std::function<std::string(std::string_view value)>;

/**
 * @brief A setting of .pash.conf that a command reads with Context::Setting(), declared for its help, for
 * `config --keys`, and for `config` to check what it writes.
 * @details pash keeps what .pash.conf already holds as written: the command still checks what it reads
 * (sdk::BoolSetting()), since the file may have been edited by hand.
 */
struct SettingDef
{
    std::string key;          ///< `<plugin>.<name>`, e.g. "cat.results"; each part `[a-z0-9][a-z0-9-]*`.
    std::string help;         ///< One line: what it does and the values it takes.
    std::string defaultValue; ///< What applies when .pash.conf does not set it, as shown; empty for none.
    SettingCheck check;       ///< Run by `config` on a new value; none takes any value.
};

class ArgSpec;

/**
 * @brief Refines the argument just declared. Returned by the ArgSpec declaration methods.
 * @details Holds the spec and an index, so it stays valid when more arguments are declared. Use it in the same
 * expression, e.g. `spec.Option("count", "-n,--count", "How many").Integer(1, 9).Default("1");`. Every method throws
 * std::invalid_argument when it does not apply to the kind of argument, e.g. Integer() on a flag.
 * @ingroup sdk_api
 */
class PASH_SDK_API ArgRef
{
public:
    ArgRef(ArgSpec& spec, std::size_t index) noexcept;

    /**
     * @brief The argument must be given. Not for flags.
     */
    ArgRef& Required();

    /**
     * @brief A positional that takes any number of values (at least one if Required()).
     */
    ArgRef& Many();

    /**
     * @brief Values per occurrence (options) or in total (positionals). `max` may be kUnlimited.
     */
    ArgRef& Values(std::size_t min, std::size_t max);

    /**
     * @brief An option that may be given more than once; the values of every occurrence accumulate.
     */
    ArgRef& Repeatable();

    /**
     * @brief The values are integers, optionally within [min, max].
     */
    ArgRef& Integer(std::optional<std::int64_t> min = std::nullopt, std::optional<std::int64_t> max = std::nullopt);

    /**
     * @brief The values are one of these words.
     */
    ArgRef& Choice(std::vector<std::string> choices);

    /**
     * @brief Leave the choices out of the help text, where a long list would crowd everything else. They are still
     * checked, and offered by tab completion. The argument's help should say where to see them, e.g. "see --keys".
     * Only after Choice().
     */
    ArgRef& HideChoices();

    /**
     * @brief What the values name. Also sets the placeholder, unless Placeholder() set one.
     */
    ArgRef& Kind(ValueKind kind);

    /**
     * @brief The placeholder shown in help, e.g. "N".
     */
    ArgRef& Placeholder(std::string text);

    /**
     * @brief The value used when the argument is not given. Must be valid for the type.
     */
    ArgRef& Default(std::string value);

    /**
     * @brief The argument may not be combined with another argument of the same spec.
     */
    ArgRef& Excludes(std::string otherName);

    /**
     * @brief Accepted, but not shown in help.
     */
    ArgRef& Hidden();

    /**
     * @brief The definition as declared so far.
     */
    const ArgDef& Def() const;

private:
    ArgDef& Mutable() const;

    ArgSpec* _spec;
    std::size_t _index;
};

/**
 * @brief The arguments of a command, or of one of its subcommands.
 * @details Filled in by Command::Define(), once, when the command is registered. The host keeps the spec, checks it
 * with Validate(), parses command lines against it and renders help from it. A spec is data: the only plugin code that
 * runs while the host uses it is the SettingCheck of a setting, when `config` writes one.
 * @code{.cpp}
 * void Define(sdk::ArgSpec& spec) const override
 * {
 *     spec.Positional("entry", "Entry to show").Kind(sdk::ValueKind::Entry);
 *     spec.Flag("show", "-s,--show", "Show sensitive fields");
 *     spec.Option("field", "-f,--field", "Fields to show").Kind(sdk::ValueKind::Field).Repeatable();
 * }
 * @endcode
 * @ingroup sdk_api
 */
class PASH_SDK_API ArgSpec
{
public:
    /// @brief Start an empty command specification. Declare subcommands with Subcommand().
    ArgSpec();
    ArgSpec(std::string name, std::string help);
    ~ArgSpec();

    ArgSpec(const ArgSpec&) = delete;
    ArgSpec& operator=(const ArgSpec&) = delete;
    ArgSpec(ArgSpec&& other) noexcept;
    ArgSpec& operator=(ArgSpec&& other) noexcept;

    /**
     * @brief A switch without a value. Read it with Arguments::Flag() or Arguments::Count().
     * @param name The argument's name.
     * @param help How `--help` describes it.
     * @param switches Short and long names, e.g. "-u,--upper".
     */
    ArgRef Flag(std::string name, std::string_view switches, std::string help);

    /**
     * @brief A switch that takes one value, or Values(min, max) values per occurrence.
     * @param name The argument's name.
     * @param help How `--help` describes it.
     * @param switches Short and long names, e.g. "-n,--count".
     */
    ArgRef Option(std::string name, std::string_view switches, std::string help);

    /**
     * @brief A value identified by its position. Optional unless Required().
     */
    ArgRef Positional(std::string name, std::string help);

    /**
     * @brief Everything from the first positional or unknown option on, passed through untouched (e.g. `test-run
     * ARGS...`).
     * @details Only in a spec without positionals and subcommands.
     */
    ArgRef Rest(std::string name, std::string help);

    /**
     * @brief Declare a subcommand, e.g. `field rename OLD NEW`.
     * @return The subcommand's own spec. The reference stays valid for the lifetime of this spec.
     */
    ArgSpec& Subcommand(std::string name, std::string help);

    /**
     * @brief Whether one of the subcommands must be given.
     */
    ArgSpec& RequireSubcommand(bool required = true);

    /**
     * @brief Declare a setting of .pash.conf the command reads (SettingDef), on the command's own spec only.
     * @param key `<plugin>.<name>`: the plugin's name first, which the host checks when the command registers.
     * @param help How `config` describes the setting.
     * @param defaultValue The value used when .pash.conf does not set one.
     * @param check What `config` runs on a new value, e.g. sdk::check::Boolean(); none takes any value.
     */
    ArgSpec& Setting(std::string key, std::string help, std::string defaultValue = {}, SettingCheck check = {});

    /**
     * @brief Check the whole tree (ARCHITECTURE.md §9.9).
     * @throws std::invalid_argument Describing the first problem found.
     */
    void Validate() const;

    // ---------- read by the host

    /**
     * @brief The subcommand name; empty for the root spec.
     */
    const std::string& Name() const noexcept;

    /// @brief Description supplied to Subcommand(), empty for an unnamed root.
    const std::string& Help() const noexcept;

    /// @brief Arguments declared at this level, in declaration order. Finish defining the spec before iterating.
    const std::vector<ArgDef>& Args() const noexcept;

    /// @brief Immediate children, owned by this specification.
    const std::vector<std::unique_ptr<ArgSpec>>& Subcommands() const noexcept;

    /// @brief Whether a command line ending at this level must name a child.
    bool SubcommandRequired() const noexcept;

    /// @brief Plugin configuration keys exposed by this command to help and `config --keys`.
    const std::vector<SettingDef>& Settings() const noexcept;

    /**
     * @brief The argument declared here (not in a parent or subcommand) under this name, or null.
     */
    const ArgDef* Find(std::string_view name) const noexcept;

    /**
     * @brief The subcommand with this name, or null.
     */
    const ArgSpec* FindSubcommand(std::string_view name) const noexcept;

private:
    friend class ArgRef;

    ArgRef Add(ArgDef def);

    void ValidateTree(std::vector<const ArgDef*>& inherited) const;

    std::string _name;
    std::string _help;
    std::vector<ArgDef> _args;
    std::vector<std::unique_ptr<ArgSpec>> _subcommands;
    std::vector<SettingDef> _settings;
    bool _requireSubcommand = false;
};

/**
 * @brief Whether a key has the form of a plugin setting: two or more parts `[a-z0-9][a-z0-9-]*` joined by dots.
 */
PASH_SDK_API bool IsSettingKey(std::string_view key) noexcept;

} // namespace pash::sdk
