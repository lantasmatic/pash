#include "pash/sdk/Arguments.h"

#include <charconv>
#include <stdexcept>
#include <utility>

namespace pash::sdk
{

namespace
{

const std::vector<std::string>& NoValues() noexcept
{
    static const std::vector<std::string> empty;
    return empty;
}

[[noreturn]] void Misuse(std::string_view name, std::string_view problem)
{
    throw std::logic_error("argument '" + std::string(name) + "' " + std::string(problem));
}

} // namespace

Arguments::Arguments() = default;

Arguments::Arguments(const ArgSpec& spec, std::vector<std::string> subcommands) : _subcommands(std::move(subcommands))
{
    const ArgSpec* current = &spec;
    Declare(*current);
    for (const std::string& name : _subcommands)
    {
        const ArgSpec* chosen = current->FindSubcommand(name);
        if (!chosen)
        {
            throw std::invalid_argument("no subcommand '" + name + "'");
        }
        for (const auto& sibling : current->Subcommands())
        {
            if (sibling.get() != chosen)
            {
                DeclareAbsent(*sibling);
            }
        }
        Declare(*chosen);
        current = chosen;
    }
    for (const auto& sub : current->Subcommands())
    {
        DeclareAbsent(*sub);
    }
    // A name may be declared in a branch that was not chosen and again on the chosen path.
    for (const auto& [name, slot] : _slots)
    {
        _absent.erase(name);
    }
}

Arguments::~Arguments() = default;

Arguments::Arguments(const Arguments&) = default;

Arguments& Arguments::operator=(const Arguments&) = default;

Arguments::Arguments(Arguments&&) noexcept = default;

Arguments& Arguments::operator=(Arguments&&) noexcept = default;

void Arguments::Declare(const ArgSpec& spec)
{
    for (const ArgDef& def : spec.Args())
    {
        Slot slot;
        slot.form = def.form;
        slot.type = def.type;
        slot.defaultValue = def.defaultValue;
        _slots.insert_or_assign(def.name, std::move(slot));
    }
}

void Arguments::DeclareAbsent(const ArgSpec& spec)
{
    for (const ArgDef& def : spec.Args())
    {
        _absent.insert(def.name);
    }
    for (const auto& sub : spec.Subcommands())
    {
        DeclareAbsent(*sub);
    }
}

const Arguments::Slot* Arguments::Find(std::string_view name) const
{
    if (const auto it = _slots.find(name); it != _slots.end())
    {
        return &it->second;
    }
    if (_absent.contains(name))
    {
        return nullptr;
    }
    Misuse(name, "is not declared");
}

Arguments::Slot& Arguments::FindForWriting(std::string_view name)
{
    if (const auto it = _slots.find(name); it != _slots.end())
    {
        return it->second;
    }
    Misuse(name, _absent.contains(name) ? "belongs to a subcommand that was not chosen" : "is not declared");
}

void Arguments::AddOccurrence(std::string_view name)
{
    Slot& slot = FindForWriting(name);
    if (slot.form != ArgDef::Form::Flag)
    {
        Misuse(name, "is not a flag");
    }
    ++slot.occurrences;
}

void Arguments::AddValue(std::string_view name, std::string value)
{
    Slot& slot = FindForWriting(name);
    if (slot.form == ArgDef::Form::Flag)
    {
        Misuse(name, "is a flag and takes no value");
    }
    slot.values.push_back(std::move(value));
}

bool Arguments::Has(std::string_view name) const
{
    return Count(name) > 0;
}

bool Arguments::Flag(std::string_view name) const
{
    const Slot* slot = Find(name);
    if (slot && slot->form != ArgDef::Form::Flag)
    {
        Misuse(name, "is not a flag");
    }
    return slot && slot->occurrences > 0;
}

std::size_t Arguments::Count(std::string_view name) const
{
    const Slot* slot = Find(name);
    if (!slot)
    {
        return 0;
    }
    return slot->form == ArgDef::Form::Flag ? slot->occurrences : slot->values.size();
}

std::optional<std::string_view> Arguments::Get(std::string_view name) const
{
    const Slot* slot = Find(name);
    if (!slot)
    {
        return std::nullopt;
    }
    if (slot->form == ArgDef::Form::Flag)
    {
        Misuse(name, "is a flag: use Flag() or Count()");
    }
    if (!slot->values.empty())
    {
        return std::string_view(slot->values.front());
    }
    if (slot->defaultValue)
    {
        return std::string_view(*slot->defaultValue);
    }
    return std::nullopt;
}

std::string_view Arguments::GetOr(std::string_view name, std::string_view fallback) const
{
    return Get(name).value_or(fallback);
}

std::optional<std::int64_t> Arguments::GetInteger(std::string_view name) const
{
    const Slot* slot = Find(name);
    if (slot && slot->type != ValueType::Integer)
    {
        Misuse(name, "is not declared with Integer()");
    }
    const auto text = Get(name);
    if (!text)
    {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const char* last = text->data() + text->size();
    const auto [end, error] = std::from_chars(text->data(), last, value);
    if (text->empty() || error != std::errc() || end != last)
    {
        Misuse(name, "holds '" + std::string(*text) + "', which is not an integer");
    }
    return value;
}

std::int64_t Arguments::Integer(std::string_view name) const
{
    const auto value = GetInteger(name);
    if (!value)
    {
        Misuse(name, "has no value and no default");
    }
    return *value;
}

const std::vector<std::string>& Arguments::All(std::string_view name) const
{
    const Slot* slot = Find(name);
    if (!slot)
    {
        return NoValues();
    }
    if (slot->form == ArgDef::Form::Flag)
    {
        Misuse(name, "is a flag: use Flag() or Count()");
    }
    return slot->values;
}

std::string_view Arguments::Subcommand(std::size_t depth) const noexcept
{
    return depth < _subcommands.size() ? std::string_view(_subcommands[depth]) : std::string_view();
}

const std::vector<std::string>& Arguments::Subcommands() const noexcept
{
    return _subcommands;
}

} // namespace pash::sdk
