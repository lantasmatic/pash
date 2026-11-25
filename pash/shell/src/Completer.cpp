#include "Completer.h"

#include "ArgParser.h"
#include "Config.h"
#include "Dispatcher.h"
#include "Tokenizer.h"

#include <pash/core/Node.h>
#include <pash/core/Vault.h>
#include <pash/core/VaultPath.h>
#include <pash/sdk/ArgSpec.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace pash::shell
{

namespace
{

bool StartsWith(std::string_view text, std::string_view prefix) noexcept
{
    return text.substr(0, prefix.size()) == prefix;
}

/**
 * @brief Collects candidates as values, then quotes and sorts them.
 */
class Candidates
{
public:
    explicit Candidates(std::string_view current) : _current(current)
    {
    }

    /**
     * @brief Offer a value if it continues what was typed.
     * @param display Shown in the list instead of the whole value, e.g. the last segment of a path.
     */
    void Offer(std::string value, std::string display = {})
    {
        if (StartsWith(value, _current))
        {
            _values.push_back({ std::move(value), std::move(display) });
        }
    }

    void MoveInto(console::Completion& completion)
    {
        std::sort(_values.begin(), _values.end(), [](const Value& a, const Value& b) { return a.text < b.text; });
        _values.erase(std::unique(_values.begin(), _values.end(),
                                  [](const Value& a, const Value& b) { return a.text == b.text; }),
                      _values.end());
        for (Value& value : _values)
        {
            completion.candidates.push_back({ QuoteWord(value.text), std::move(value.display) });
        }
        // A unique group or directory ends in '/': the user goes on typing inside it.
        if (completion.candidates.size() == 1 && completion.candidates.front().text.ends_with('/'))
        {
            completion.appendSpace = false;
        }
    }

private:
    struct Value
    {
        std::string text;
        std::string display;
    };

    std::string_view _current;
    std::vector<Value> _values;
};

const sdk::ArgDef* FindRest(const sdk::ArgSpec& spec) noexcept
{
    for (const sdk::ArgDef& def : spec.Args())
    {
        if (def.form == sdk::ArgDef::Form::Rest)
        {
            return &def;
        }
    }
    return nullptr;
}

/**
 * @brief The flag or option a switch word names, searching the spec and its parents.
 * @param valueAttached Set if an option's value is in the same word (`--count=3`, `-n3`).
 */
const sdk::ArgDef* FindSwitch(const std::vector<const sdk::ArgSpec*>& path, std::string_view word, bool& valueAttached)
{
    valueAttached = false;
    const auto find = [&](auto matches) -> const sdk::ArgDef* {
        for (auto it = path.rbegin(); it != path.rend(); ++it)
        {
            for (const sdk::ArgDef& def : (*it)->Args())
            {
                if ((def.form == sdk::ArgDef::Form::Flag || def.form == sdk::ArgDef::Form::Option) && matches(def))
                {
                    return &def;
                }
            }
        }
        return nullptr;
    };

    if (word.starts_with("--"))
    {
        std::string_view name = word.substr(2);
        if (const std::size_t equals = name.find('='); equals != std::string_view::npos)
        {
            name = name.substr(0, equals);
            valueAttached = true;
        }
        return find([&](const sdk::ArgDef& def) {
            return std::find(def.longNames.begin(), def.longNames.end(), name) != def.longNames.end();
        });
    }

    // Bundled short switches: flags, possibly ending in an option (`-rf`, `-vn3`).
    const sdk::ArgDef* last = nullptr;
    for (std::size_t i = 1; i < word.size(); ++i)
    {
        const char c = word[i];
        last = find([&](const sdk::ArgDef& def) {
            return std::find(def.shortNames.begin(), def.shortNames.end(), c) != def.shortNames.end();
        });
        if (!last)
        {
            return nullptr;
        }
        if (last->form == sdk::ArgDef::Form::Option)
        {
            valueAttached = i + 1 < word.size();
            return last;
        }
    }
    return last;
}

/**
 * @brief The positional that the value at `index` goes to, filling positionals left to right.
 * @param scoped Inside a nested scope an optional leading ENTRY is given by the scope, so values start after it.
 */
const sdk::ArgDef* PositionalFor(const sdk::ArgSpec& spec, std::size_t index, bool scoped)
{
    const std::vector<const sdk::ArgDef*> positionals = AssignedPositionals(spec, scoped);

    std::size_t used = 0;
    for (const sdk::ArgDef* def : positionals)
    {
        if (def->maxValues == sdk::kUnlimited || index < used + def->maxValues)
        {
            return def;
        }
        used += def->maxValues;
    }
    return nullptr;
}

} // namespace

std::string Completer::ExpandWord(std::string_view raw, const std::string& text) const
{
    // The words before the cursor are context, such as the entry whose fields are completed: read them the way the
    // dispatcher will, with `$N` and `$NAME`. Anything that would not tokenize is taken as typed.
    try
    {
        std::vector<std::string> words = Tokenize(raw, _session.LineExpansions(false));
        if (words.size() == 1)
        {
            return std::move(words.front());
        }
    }
    catch (const std::exception&)
    {
        // an unknown `$N` or `$NAME`
    }
    return text;
}

Completer::Completer(const CommandRegistry& registry, const SessionImpl& session, const ProfileStore& profiles) noexcept
    : _registry(registry), _session(session), _profiles(profiles)
{
}

console::Completion Completer::Complete(std::string_view line, std::size_t cursor, DispatchMode mode) const
{
    console::Completion completion;
    try
    {
        cursor = std::min(cursor, line.size());
        PartialLine partial = TokenizePartial(line.substr(0, cursor));
        std::vector<PartialWord>& words = partial.words;

        std::string current;
        completion.start = cursor;
        if (!partial.atWordStart && !words.empty())
        {
            current = words.back().text;
            completion.start = words.back().begin;
            words.pop_back();
        }
        completion.end = cursor;

        // ---------- `$NAME`: a variable, in any word but the command name. Offered as typed, never quoted.
        if (!words.empty() && !partial.atWordStart)
        {
            const std::string_view raw = line.substr(completion.start, cursor - completion.start);
            const std::string_view prefix = raw.substr(std::min<std::size_t>(1, raw.size()));
            if (raw.starts_with('$') && (prefix.empty() || IsVariableName(prefix)))
            {
                for (const auto& [name, value] : _session.Variables())
                {
                    if (StartsWith(name, prefix))
                    {
                        completion.candidates.push_back({ "$" + name, {} });
                    }
                }
                return completion;
            }
        }

        Candidates candidates(current);

        const auto offerCommands = [&] {
            for (const RegisteredCommand* entry : _registry.Commands())
            {
                if (entry->hidden || !Dispatcher::Offered(*entry, mode))
                {
                    continue;
                }
                candidates.Offer(entry->name);
                for (const std::string& alias : entry->aliases)
                {
                    candidates.Offer(alias);
                }
            }
        };

        // ---------- the command name
        if (words.empty())
        {
            offerCommands();
            candidates.MoveInto(completion);
            return completion;
        }
        const RegisteredCommand* entry = _registry.Find(words.front().text);
        if (!entry || !Dispatcher::Offered(*entry, mode))
        {
            return completion;
        }

        // ---------- replay the words before the cursor against the spec
        std::vector<const sdk::ArgSpec*> path{ &entry->spec };
        const sdk::ArgSpec* spec = &entry->spec;
        const sdk::ArgDef* rest = FindRest(*spec);
        const sdk::ArgDef* pending = nullptr; // an option still waiting for its value
        std::size_t pendingValues = 0;
        bool endOfOptions = false;
        std::vector<std::string> positionals;
        for (std::size_t i = 1; i < words.size(); ++i)
        {
            const std::string& word = words[i].text;
            if (pendingValues > 0)
            {
                --pendingValues;
                continue;
            }
            if (rest && (!positionals.empty() || endOfOptions))
            {
                return completion; // everything from here belongs to the command (`git ARGS...`)
            }
            if (!endOfOptions && word == "--")
            {
                endOfOptions = true;
                continue;
            }
            if (!endOfOptions && word.size() > 1 && word.front() == '-')
            {
                bool attached = false;
                const sdk::ArgDef* def = FindSwitch(path, word, attached);
                if (def && def->form == sdk::ArgDef::Form::Option && !attached)
                {
                    pending = def;
                    pendingValues = std::max<std::size_t>(def->minValues, 1);
                }
                continue;
            }
            if (!spec->Subcommands().empty())
            {
                if (const sdk::ArgSpec* sub = spec->FindSubcommand(word))
                {
                    spec = sub;
                    path.push_back(sub);
                    rest = FindRest(*spec);
                    continue;
                }
            }
            if (rest)
            {
                return completion;
            }
            positionals.push_back(ExpandWord(line.substr(words[i].begin, words[i].end - words[i].begin), word));
        }

        const bool scoped = _session.Scope().has_value();
        const auto offerValues = [&](const sdk::ArgDef& def) {
            for (const std::string& choice : def.choices)
            {
                candidates.Offer(choice);
            }
            switch (def.kind)
            {
            case sdk::ValueKind::Text:
                break;
            case sdk::ValueKind::Command:
                offerCommands();
                break;
            case sdk::ValueKind::Profile:
                for (const ProfileEntry& profile : _profiles.List())
                {
                    if (profile.state != ProfileState::Legacy)
                    {
                        candidates.Offer(profile.name);
                    }
                }
                break;
            case sdk::ValueKind::Group:
            case sdk::ValueKind::Entry:
            case sdk::ValueKind::Path: {
                const core::Vault* vault = _session.VaultView();
                if (!vault)
                {
                    break; // locked: completion never prompts
                }
                const std::size_t slash = current.rfind('/');
                const std::string directory = slash == std::string::npos ? std::string() : current.substr(0, slash + 1);
                const core::VaultPath base =
                    directory.empty() ? _session.Cwd() : core::VaultPath::Parse(directory, _session.Cwd());
                const core::Node* node = vault->Find(base);
                const core::Group* group = node ? node->AsGroup() : nullptr;
                if (!group)
                {
                    break;
                }
                for (const core::Node& child : group->Children())
                {
                    if (child.AsGroup())
                    {
                        candidates.Offer(directory + child.Name() + "/", child.Name() + "/");
                    }
                    else if (def.kind != sdk::ValueKind::Group)
                    {
                        candidates.Offer(directory + child.Name(), child.Name());
                    }
                }
                break;
            }
            case sdk::ValueKind::Field: {
                const core::Vault* vault = _session.VaultView();
                if (!vault)
                {
                    break;
                }
                // The entry is the value given to an Entry positional, or else the nested scope.
                std::optional<core::VaultPath> target = _session.Scope();
                for (std::size_t i = 0; i < positionals.size(); ++i)
                {
                    const sdk::ArgDef* given = PositionalFor(*spec, i, scoped);
                    if (given && given->kind == sdk::ValueKind::Entry)
                    {
                        target = _session.Resolve(positionals[i]);
                    }
                }
                const core::Node* node = target ? vault->Find(*target) : nullptr;
                if (const core::Entry* found = node ? node->AsEntry() : nullptr)
                {
                    for (const core::Field& field : found->Fields())
                    {
                        candidates.Offer(field.name);
                    }
                }
                break;
            }
            case sdk::ValueKind::Setting:
                for (const ConfigKey& key : ConfigKeys())
                {
                    candidates.Offer(std::string(key.name));
                }
                for (const RegisteredCommand* command : _registry.Commands())
                {
                    for (const sdk::SettingDef& setting : command->spec.Settings())
                    {
                        candidates.Offer(setting.key);
                    }
                }
                break;
            case sdk::ValueKind::File: {
#ifdef PASH_PLATFORM_WINDOWS
                // Windows paths also use '\' (typed quoted, or as "\\"): split there too.
                const std::size_t slash = current.find_last_of("/\\");
#else
                const std::size_t slash = current.rfind('/');
#endif
                const std::string directory = slash == std::string::npos ? std::string() : current.substr(0, slash + 1);
                const std::string leaf = current.substr(directory.size());
                std::error_code error;
                for (const auto& item : std::filesystem::directory_iterator(directory.empty() ? "." : directory, error))
                {
                    const std::string name = item.path().filename().string();
                    if (leaf.empty() && name.starts_with('.'))
                    {
                        continue; // like bash: hidden files only when asked for
                    }
                    std::error_code ignored;
                    if (item.is_directory(ignored))
                    {
                        candidates.Offer(directory + name + "/", name + "/");
                    }
                    else
                    {
                        candidates.Offer(directory + name, name);
                    }
                }
                break;
            }
            }
        };

        // ---------- what the word at the cursor is
        if (pendingValues > 0 && pending)
        {
            offerValues(*pending);
        }
        else if (!endOfOptions && current.starts_with('-'))
        {
            for (const sdk::ArgSpec* level : path)
            {
                for (const sdk::ArgDef& def : level->Args())
                {
                    if (def.hidden || (def.form != sdk::ArgDef::Form::Flag && def.form != sdk::ArgDef::Form::Option))
                    {
                        continue;
                    }
                    for (const std::string& name : def.longNames)
                    {
                        candidates.Offer("--" + name);
                    }
                    for (const char name : def.shortNames)
                    {
                        candidates.Offer(std::string("-") + name);
                    }
                }
            }
            candidates.Offer("--help");
        }
        else if (!spec->Subcommands().empty())
        {
            for (const auto& sub : spec->Subcommands())
            {
                candidates.Offer(sub->Name());
            }
        }
        else if (const sdk::ArgDef* def = PositionalFor(*spec, positionals.size(), scoped))
        {
            offerValues(*def);
        }
        candidates.MoveInto(completion);
    }
    catch (const std::exception&)
    {
        // A half-typed path that does not parse, an unreadable directory: offer nothing.
        completion.candidates.clear();
    }
    return completion;
}

} // namespace pash::shell
