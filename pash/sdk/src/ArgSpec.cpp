#include "pash/sdk/ArgSpec.h"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>

namespace pash::sdk
{

namespace
{

bool IsLowerAlnum(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

bool IsAsciiAlnum(char c) noexcept
{
    return IsLowerAlnum(c) || (c >= 'A' && c <= 'Z');
}

/**
 * @brief `[a-z0-9][a-z0-9-]*`: argument names, long switch names and subcommand names.
 */
bool IsValidName(std::string_view name) noexcept
{
    if (name.empty() || !IsLowerAlnum(name.front()))
    {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](char c) { return IsLowerAlnum(c) || c == '-'; });
}

std::string Upper(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; });
    return result;
}

std::string_view KindPlaceholder(ValueKind kind) noexcept
{
    switch (kind)
    {
    case ValueKind::Text:
        return {};
    case ValueKind::Command:
        return "COMMAND";
    case ValueKind::Group:
        return "GROUP";
    case ValueKind::Entry:
        return "ENTRY";
    case ValueKind::Path:
        return "PATH";
    case ValueKind::Field:
        return "FIELD";
    case ValueKind::Profile:
        return "PROFILE";
    case ValueKind::File:
        return "FILE";
    case ValueKind::Setting:
        return "KEY";
    }
    return {};
}

std::string AutoPlaceholder(const ArgDef& def)
{
    const std::string_view fromKind = KindPlaceholder(def.kind);
    return fromKind.empty() ? Upper(def.name) : std::string(fromKind);
}

std::optional<std::int64_t> ParseInteger(std::string_view text) noexcept
{
    std::int64_t value = 0;
    const char* first = text.data();
    const char* last = text.data() + text.size();
    const auto [end, error] = std::from_chars(first, last, value);
    if (text.empty() || error != std::errc() || end != last)
    {
        return std::nullopt;
    }
    return value;
}

[[noreturn]] void Fail(std::string_view subject, std::string_view problem)
{
    throw std::invalid_argument(std::string(subject) + ": " + std::string(problem));
}

std::string Subject(const ArgDef& def)
{
    return "argument '" + def.name + "'";
}

std::string_view FormName(ArgDef::Form form) noexcept
{
    switch (form)
    {
    case ArgDef::Form::Flag:
        return "a flag";
    case ArgDef::Form::Option:
        return "an option";
    case ArgDef::Form::Positional:
        return "a positional";
    case ArgDef::Form::Rest:
        return "the rest";
    }
    return "an argument";
}

/**
 * @brief Throw unless the argument has one of the given forms.
 */
void Expect(const ArgDef& def, std::string_view what, std::initializer_list<ArgDef::Form> forms)
{
    if (std::find(forms.begin(), forms.end(), def.form) == forms.end())
    {
        Fail(Subject(def), std::string(what) + " does not apply to " + std::string(FormName(def.form)));
    }
}

/**
 * @brief Parse "-n,--count" into the short and long names of a flag or option.
 */
void ParseSwitches(std::string_view switches, ArgDef& def)
{
    while (true)
    {
        const std::size_t comma = switches.find(',');
        std::string_view item = switches.substr(0, comma);
        while (!item.empty() && item.front() == ' ')
        {
            item.remove_prefix(1);
        }
        while (!item.empty() && item.back() == ' ')
        {
            item.remove_suffix(1);
        }

        if (item.size() > 2 && item.starts_with("--") && IsValidName(item.substr(2)))
        {
            if (item == "--help")
            {
                Fail(Subject(def), "'--help' is reserved");
            }
            def.longNames.emplace_back(item.substr(2));
        }
        else if (item.size() == 2 && item.front() == '-' && IsAsciiAlnum(item.back()))
        {
            if (item.back() == 'h')
            {
                Fail(Subject(def), "'-h' is reserved");
            }
            def.shortNames.push_back(item.back());
        }
        else
        {
            Fail(Subject(def), "invalid switch '" + std::string(item) + "' (expected -x or --name)");
        }

        if (comma == std::string_view::npos)
        {
            break;
        }
        switches.remove_prefix(comma + 1);
    }
}

void CheckValue(const ArgDef& def, const std::string& value, std::string_view what)
{
    if (def.type == ValueType::Integer)
    {
        const auto number = ParseInteger(value);
        if (!number)
        {
            Fail(Subject(def), std::string(what) + " '" + value + "' is not an integer");
        }
        if ((def.min && *number < *def.min) || (def.max && *number > *def.max))
        {
            Fail(Subject(def), std::string(what) + " '" + value + "' is out of range");
        }
    }
    else if (def.type == ValueType::Choice)
    {
        if (std::find(def.choices.begin(), def.choices.end(), value) == def.choices.end())
        {
            Fail(Subject(def), std::string(what) + " '" + value + "' is not one of the choices");
        }
    }
}

} // namespace

// ---------- ArgRef

ArgRef::ArgRef(ArgSpec& spec, std::size_t index) noexcept : _spec(&spec), _index(index)
{
}

ArgDef& ArgRef::Mutable() const
{
    return _spec->_args.at(_index);
}

const ArgDef& ArgRef::Def() const
{
    return Mutable();
}

ArgRef& ArgRef::Required()
{
    ArgDef& def = Mutable();
    Expect(def, "Required()", { ArgDef::Form::Option, ArgDef::Form::Positional, ArgDef::Form::Rest });
    def.required = true;
    return *this;
}

ArgRef& ArgRef::Many()
{
    ArgDef& def = Mutable();
    Expect(def, "Many()", { ArgDef::Form::Positional });
    def.maxValues = kUnlimited;
    return *this;
}

ArgRef& ArgRef::Values(std::size_t min, std::size_t max)
{
    ArgDef& def = Mutable();
    Expect(def, "Values()", { ArgDef::Form::Option, ArgDef::Form::Positional });
    if (min < 1 || max < min)
    {
        Fail(Subject(def), "Values() needs 1 <= min <= max");
    }
    def.minValues = min;
    def.maxValues = max;
    return *this;
}

ArgRef& ArgRef::Repeatable()
{
    ArgDef& def = Mutable();
    Expect(def, "Repeatable()", { ArgDef::Form::Option });
    def.repeatable = true;
    return *this;
}

ArgRef& ArgRef::Integer(std::optional<std::int64_t> min, std::optional<std::int64_t> max)
{
    ArgDef& def = Mutable();
    Expect(def, "Integer()", { ArgDef::Form::Option, ArgDef::Form::Positional });
    if (min && max && *min > *max)
    {
        Fail(Subject(def), "Integer() needs min <= max");
    }
    def.type = ValueType::Integer;
    def.min = min;
    def.max = max;
    def.choices.clear();
    def.choicesHidden = false;
    return *this;
}

ArgRef& ArgRef::Choice(std::vector<std::string> choices)
{
    ArgDef& def = Mutable();
    Expect(def, "Choice()", { ArgDef::Form::Option, ArgDef::Form::Positional });
    if (choices.empty())
    {
        Fail(Subject(def), "Choice() needs at least one choice");
    }
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        if (choices[i].empty() || std::find(choices.begin(), choices.begin() + static_cast<std::ptrdiff_t>(i),
                                            choices[i]) != choices.begin() + static_cast<std::ptrdiff_t>(i))
        {
            Fail(Subject(def), "Choice() needs distinct, non-empty choices");
        }
    }
    def.type = ValueType::Choice;
    def.choices = std::move(choices);
    def.min.reset();
    def.max.reset();
    return *this;
}

ArgRef& ArgRef::HideChoices()
{
    ArgDef& def = Mutable();
    if (def.type != ValueType::Choice)
    {
        Fail(Subject(def), "HideChoices() needs Choice() first");
    }
    def.choicesHidden = true;
    return *this;
}

ArgRef& ArgRef::Kind(ValueKind kind)
{
    ArgDef& def = Mutable();
    Expect(def, "Kind()", { ArgDef::Form::Option, ArgDef::Form::Positional, ArgDef::Form::Rest });
    const bool automatic = def.placeholder == AutoPlaceholder(def);
    def.kind = kind;
    if (automatic)
    {
        def.placeholder = AutoPlaceholder(def);
    }
    return *this;
}

ArgRef& ArgRef::Placeholder(std::string text)
{
    ArgDef& def = Mutable();
    Expect(def, "Placeholder()", { ArgDef::Form::Option, ArgDef::Form::Positional, ArgDef::Form::Rest });
    if (text.empty())
    {
        Fail(Subject(def), "Placeholder() needs a non-empty text");
    }
    def.placeholder = std::move(text);
    return *this;
}

ArgRef& ArgRef::Default(std::string value)
{
    ArgDef& def = Mutable();
    Expect(def, "Default()", { ArgDef::Form::Option, ArgDef::Form::Positional });
    def.defaultValue = std::move(value);
    return *this;
}

ArgRef& ArgRef::Excludes(std::string otherName)
{
    ArgDef& def = Mutable();
    def.excludes.push_back(std::move(otherName));
    return *this;
}

ArgRef& ArgRef::Hidden()
{
    Mutable().hidden = true;
    return *this;
}

// ---------- ArgSpec

ArgSpec::ArgSpec() = default;

ArgSpec::ArgSpec(std::string name, std::string help) : _name(std::move(name)), _help(std::move(help))
{
}

ArgSpec::~ArgSpec() = default;

ArgSpec::ArgSpec(ArgSpec&& other) noexcept = default;

ArgSpec& ArgSpec::operator=(ArgSpec&& other) noexcept = default;

ArgRef ArgSpec::Add(ArgDef def)
{
    if (!IsValidName(def.name))
    {
        Fail(Subject(def), "invalid name (expected [a-z0-9][a-z0-9-]*)");
    }
    _args.push_back(std::move(def));
    return ArgRef(*this, _args.size() - 1);
}

ArgRef ArgSpec::Flag(std::string name, std::string_view switches, std::string help)
{
    ArgDef def;
    def.form = ArgDef::Form::Flag;
    def.name = std::move(name);
    def.help = std::move(help);
    def.minValues = 0;
    def.maxValues = 0;
    ParseSwitches(switches, def);
    return Add(std::move(def));
}

ArgRef ArgSpec::Option(std::string name, std::string_view switches, std::string help)
{
    ArgDef def;
    def.form = ArgDef::Form::Option;
    def.name = std::move(name);
    def.help = std::move(help);
    def.placeholder = AutoPlaceholder(def);
    ParseSwitches(switches, def);
    return Add(std::move(def));
}

ArgRef ArgSpec::Positional(std::string name, std::string help)
{
    ArgDef def;
    def.form = ArgDef::Form::Positional;
    def.name = std::move(name);
    def.help = std::move(help);
    def.placeholder = AutoPlaceholder(def);
    return Add(std::move(def));
}

ArgRef ArgSpec::Rest(std::string name, std::string help)
{
    ArgDef def;
    def.form = ArgDef::Form::Rest;
    def.name = std::move(name);
    def.help = std::move(help);
    def.placeholder = AutoPlaceholder(def);
    def.minValues = 1;
    def.maxValues = kUnlimited;
    return Add(std::move(def));
}

ArgSpec& ArgSpec::Subcommand(std::string name, std::string help)
{
    if (!IsValidName(name))
    {
        Fail("subcommand '" + name + "'", "invalid name (expected [a-z0-9][a-z0-9-]*)");
    }
    _subcommands.push_back(std::make_unique<ArgSpec>(std::move(name), std::move(help)));
    return *_subcommands.back();
}

ArgSpec& ArgSpec::RequireSubcommand(bool required)
{
    _requireSubcommand = required;
    return *this;
}

ArgSpec& ArgSpec::Setting(std::string key, std::string help, std::string defaultValue, SettingCheck check)
{
    if (!IsSettingKey(key))
    {
        Fail("setting '" + key + "'", "invalid key (expected <plugin>.<name>, each part [a-z0-9][a-z0-9-]*)");
    }
    _settings.push_back({ std::move(key), std::move(help), std::move(defaultValue), std::move(check) });
    return *this;
}

void ArgSpec::Validate() const
{
    for (std::size_t i = 0; i < _settings.size(); ++i)
    {
        if (!IsSettingKey(_settings[i].key))
        {
            Fail("setting '" + _settings[i].key + "'",
                 "invalid key (expected <plugin>.<name>, each part [a-z0-9][a-z0-9-]*)");
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            if (_settings[j].key == _settings[i].key)
            {
                Fail("setting '" + _settings[i].key + "'", "declared twice");
            }
        }
    }
    // Settings belong to the command: a subcommand reads the same .pash.conf.
    std::vector<const ArgSpec*> pending;
    for (const auto& sub : _subcommands)
    {
        pending.push_back(sub.get());
    }
    while (!pending.empty())
    {
        const ArgSpec* sub = pending.back();
        pending.pop_back();
        if (!sub->_settings.empty())
        {
            Fail("subcommand '" + sub->_name + "'", "settings are declared on the command, not on a subcommand");
        }
        for (const auto& nested : sub->_subcommands)
        {
            pending.push_back(nested.get());
        }
    }

    std::vector<const ArgDef*> inherited;
    ValidateTree(inherited);
}

void ArgSpec::ValidateTree(std::vector<const ArgDef*>& inherited) const
{
    const std::size_t inheritedCount = inherited.size();
    std::size_t positionals = 0;
    std::size_t rests = 0;
    bool afterUnbounded = false;

    for (const ArgDef& def : _args)
    {
        if (!IsValidName(def.name))
        {
            Fail(Subject(def), "invalid name (expected [a-z0-9][a-z0-9-]*)");
        }

        // Names and switches are unique along the path from the root, because a subcommand's arguments land in the
        // same Arguments as its parents', and CLI11 would reject a switch that shadows a parent's.
        for (const ArgDef* other : inherited)
        {
            if (other->name == def.name)
            {
                Fail(Subject(def), "declared twice");
            }
            for (char c : def.shortNames)
            {
                if (std::find(other->shortNames.begin(), other->shortNames.end(), c) != other->shortNames.end())
                {
                    Fail(Subject(def), std::string("switch '-") + c + "' is already used by '" + other->name + "'");
                }
            }
            for (const std::string& name : def.longNames)
            {
                if (std::find(other->longNames.begin(), other->longNames.end(), name) != other->longNames.end())
                {
                    Fail(Subject(def), "switch '--" + name + "' is already used by '" + other->name + "'");
                }
            }
        }
        for (std::size_t i = 0; i < def.shortNames.size(); ++i)
        {
            if (std::count(def.shortNames.begin(), def.shortNames.end(), def.shortNames[i]) > 1)
            {
                Fail(Subject(def), std::string("switch '-") + def.shortNames[i] + "' is listed twice");
            }
        }
        for (const std::string& name : def.longNames)
        {
            if (std::count(def.longNames.begin(), def.longNames.end(), name) > 1)
            {
                Fail(Subject(def), "switch '--" + name + "' is listed twice");
            }
        }

        switch (def.form)
        {
        case ArgDef::Form::Flag:
            if (def.shortNames.empty() && def.longNames.empty())
            {
                Fail(Subject(def), "a flag needs a switch");
            }
            if (def.required || def.defaultValue || def.type != ValueType::String)
            {
                Fail(Subject(def), "a flag takes no value");
            }
            break;
        case ArgDef::Form::Option:
            if (def.shortNames.empty() && def.longNames.empty())
            {
                Fail(Subject(def), "an option needs a switch");
            }
            if (def.minValues < 1 || def.maxValues < def.minValues)
            {
                Fail(Subject(def), "needs 1 <= minimum values <= maximum values");
            }
            break;
        case ArgDef::Form::Positional:
            if (def.minValues < 1 || def.maxValues < def.minValues)
            {
                Fail(Subject(def), "needs 1 <= minimum values <= maximum values");
            }
            if (afterUnbounded && !def.required)
            {
                Fail(Subject(def), "an optional positional after one that takes any number of values is unreachable");
            }
            if (def.maxValues == kUnlimited)
            {
                if (afterUnbounded)
                {
                    Fail(Subject(def), "only one positional may take any number of values");
                }
                afterUnbounded = true;
            }
            ++positionals;
            break;
        case ArgDef::Form::Rest:
            ++rests;
            if (def.defaultValue || def.type != ValueType::String)
            {
                Fail(Subject(def), "the rest is passed through unchecked");
            }
            break;
        }

        if (def.type == ValueType::Integer && def.min && def.max && *def.min > *def.max)
        {
            Fail(Subject(def), "needs min <= max");
        }
        if (def.type == ValueType::Choice && def.choices.empty())
        {
            Fail(Subject(def), "needs at least one choice");
        }
        if (def.defaultValue)
        {
            if (def.required)
            {
                Fail(Subject(def), "a required argument cannot have a default");
            }
            CheckValue(def, *def.defaultValue, "default");
        }

        for (const std::string& target : def.excludes)
        {
            if (target == def.name)
            {
                Fail(Subject(def), "cannot exclude itself");
            }
            const bool local =
                std::any_of(_args.begin(), _args.end(), [&](const ArgDef& other) { return other.name == target; });
            if (!local)
            {
                Fail(Subject(def), "excludes '" + target + "', which is not declared in the same spec");
            }
        }

        inherited.push_back(&def);
    }

    const std::string where = _name.empty() ? std::string("command") : "subcommand '" + _name + "'";
    if (rests > 1)
    {
        Fail(where, "declares the rest more than once");
    }
    if (rests > 0 && (positionals > 0 || !_subcommands.empty()))
    {
        Fail(where, "the rest cannot be combined with positionals or subcommands");
    }
    if (positionals > 0 && !_subcommands.empty())
    {
        Fail(where, "positionals cannot be combined with subcommands");
    }
    if (_requireSubcommand && _subcommands.empty())
    {
        Fail(where, "requires a subcommand but declares none");
    }

    for (std::size_t i = 0; i < _subcommands.size(); ++i)
    {
        const ArgSpec& sub = *_subcommands[i];
        if (!IsValidName(sub._name))
        {
            Fail("subcommand '" + sub._name + "'", "invalid name (expected [a-z0-9][a-z0-9-]*)");
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            if (_subcommands[j]->_name == sub._name)
            {
                Fail("subcommand '" + sub._name + "'", "declared twice");
            }
        }
        sub.ValidateTree(inherited);
    }

    inherited.resize(inheritedCount);
}

const std::string& ArgSpec::Name() const noexcept
{
    return _name;
}

const std::string& ArgSpec::Help() const noexcept
{
    return _help;
}

const std::vector<ArgDef>& ArgSpec::Args() const noexcept
{
    return _args;
}

const std::vector<std::unique_ptr<ArgSpec>>& ArgSpec::Subcommands() const noexcept
{
    return _subcommands;
}

bool ArgSpec::SubcommandRequired() const noexcept
{
    return _requireSubcommand;
}

const std::vector<SettingDef>& ArgSpec::Settings() const noexcept
{
    return _settings;
}

bool IsSettingKey(std::string_view key) noexcept
{
    std::size_t parts = 0;
    while (true)
    {
        const std::size_t dot = key.find('.');
        if (!IsValidName(key.substr(0, dot)))
        {
            return false;
        }
        ++parts;
        if (dot == std::string_view::npos)
        {
            break;
        }
        key.remove_prefix(dot + 1);
    }
    return parts >= 2;
}

const ArgDef* ArgSpec::Find(std::string_view name) const noexcept
{
    const auto it = std::find_if(_args.begin(), _args.end(), [&](const ArgDef& def) { return def.name == name; });
    return it == _args.end() ? nullptr : &*it;
}

const ArgSpec* ArgSpec::FindSubcommand(std::string_view name) const noexcept
{
    const auto it = std::find_if(_subcommands.begin(), _subcommands.end(),
                                 [&](const std::unique_ptr<ArgSpec>& sub) { return sub->_name == name; });
    return it == _subcommands.end() ? nullptr : it->get();
}

} // namespace pash::sdk
