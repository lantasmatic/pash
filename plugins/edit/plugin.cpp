// edit: change an entry's fields and its note (ARCHITECTURE.md §5.7, §12.2).

#include <pash/algo/SecureString.h>
#include <pash/algo/Wipe.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>
#include <pash/console/Text.h>
#include <pash/core/Names.h>
#include <pash/sdk/sdk.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace
{

using namespace pash;

constexpr std::size_t kMaxNote = std::size_t{ 1 } << 20; // a note from standard input

std::string Quote(std::string_view text)
{
    return "'" + console::EscapeControls(text) + "'";
}

/**
 * @brief Where a new field or note goes: the entry, which must be an entry if it exists, or else can be created.
 * @details Checked before any value is asked for, so nothing is typed in vain.
 */
const core::Entry* CheckTarget(const core::Vault& vault, const core::VaultPath& path)
{
    if (const core::Node* node = vault.Find(path))
    {
        if (!node->IsEntry())
        {
            throw sdk::Error(sdk::ExitCode::Error, Quote(path.ToString()) + " is a group");
        }
        return node->AsEntry();
    }
    const core::Node* parent = vault.Find(path.Parent());
    if (!parent || !parent->IsGroup())
    {
        throw sdk::Error(sdk::ExitCode::Error, "there is no group " + Quote(path.Parent().ToString()),
                         "create it with 'mkdir -p'");
    }
    return nullptr;
}

void CreateIfMissing(core::Vault& vault, const core::VaultPath& path)
{
    if (!vault.Find(path))
    {
        vault.CreateEntry(path, false);
    }
}

class EditCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        // All three optional: a required FIELD would take the place of ENTRY. Run() checks the combinations.
        spec.Positional("entry", "Entry to edit, created if it is missing (in a nested shell: its entry)")
            .Kind(sdk::ValueKind::Entry);
        spec.Positional("field", "Field to change: its name, or its position from 0. With --note: the note's text")
            .Kind(sdk::ValueKind::Field);
        spec.Positional("value",
                        "Its new value; without one, it is asked for. A value starting with '-' needs '--' before it, "
                        "and a line starting with a space stays out of the history")
            .Placeholder("VALUE");
        spec.Flag("sensitive", "-s,--sensitive", "Mark the field sensitive: masked unless asked for").Excludes("plain");
        spec.Flag("plain", "-p,--plain", "Mark the field not sensitive");
        spec.Flag("stdin", "--stdin", "Read the value from the next line of standard input; with --note, all of it")
            .Excludes("value");
        spec.Flag("delete", "-d,--delete", "Delete the field")
            .Excludes("value")
            .Excludes("stdin")
            .Excludes("sensitive")
            .Excludes("plain");
        spec.Option("rename", "-r,--rename", "Rename the field; it keeps its place")
            .Placeholder("NAME")
            .Excludes("value")
            .Excludes("stdin")
            .Excludes("delete")
            .Excludes("sensitive")
            .Excludes("plain");
        spec.Option("move", "-m,--move", "Move the field to this position, from 0")
            .Integer(0)
            .Placeholder("N")
            .Excludes("value")
            .Excludes("stdin")
            .Excludes("delete")
            .Excludes("rename")
            .Excludes("sensitive")
            .Excludes("plain");
        spec.Flag("note", "-n,--note",
                  "Set the note rather than a field: the text takes FIELD's place, and '' removes it. Without one, "
                  "it is edited on the terminal")
            .Excludes("value")
            .Excludes("delete")
            .Excludes("rename")
            .Excludes("move")
            .Excludes("sensitive")
            .Excludes("plain");
    }

    std::uint32_t Flags(const sdk::Arguments& args) const override
    {
        // What has to ask on the terminal, so that without one pash stops before asking for the master password.
        const bool given = args.Has("field") || args.Flag("stdin");
        if (args.Flag("note"))
        {
            return given ? sdk::CommandFlag::None : sdk::CommandFlag::Interactive;
        }
        const bool change = args.Flag("delete") || args.Has("rename") || args.Has("move") || args.Flag("sensitive") ||
                            args.Flag("plain");
        return args.Has("field") && (args.Has("value") || args.Flag("stdin") || change) ? sdk::CommandFlag::None
                                                                                        : sdk::CommandFlag::Interactive;
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        const core::VaultPath path = sdk::arg::EntryOrScope(ctx, args, "entry");
        if (args.Flag("note"))
        {
            SetNote(ctx, args, path);
            return sdk::ExitCode::Ok;
        }
        const auto field = args.Get("field");
        if (!field)
        {
            throw sdk::Error(sdk::ExitCode::Usage, "name the FIELD to change",
                             "edit ENTRY FIELD VALUE sets a field; editing on the terminal comes later");
        }

        core::Vault& vault = ctx.EditVault();
        if (args.Flag("delete"))
        {
            vault.RemoveField(path, *field);
        }
        else if (const auto name = args.Get("rename"))
        {
            vault.RenameField(path, *field, *name);
        }
        else if (args.Has("move"))
        {
            vault.MoveField(path, *field, static_cast<std::size_t>(args.Integer("move")));
        }
        else
        {
            SetField(ctx, args, path, std::string(*field));
        }
        return sdk::ExitCode::Ok;
    }

private:
    /**
     * @brief Set a field's value or mark it: `edit ENTRY FIELD [VALUE] [-s|-p] [--stdin]`.
     */
    static void SetField(sdk::Context& ctx, const sdk::Arguments& args, const core::VaultPath& path,
                         const std::string& selector)
    {
        core::Vault& vault = ctx.EditVault();
        const core::Entry* entry = CheckTarget(vault, path);
        const core::Field* existing = entry ? entry->FindField(selector) : nullptr;
        if (!existing && core::IsFieldIndexSelector(selector))
        {
            throw sdk::Error(sdk::ExitCode::Error, "no field " + Quote(selector) + " in " + Quote(path.ToString()),
                             "a number names a field by its position, which only an existing field has");
        }
        if (!existing)
        {
            core::ValidateFieldName(selector); // before asking for a value
        }
        std::optional<bool> sensitive;
        if (args.Flag("sensitive") || args.Flag("plain"))
        {
            sensitive = args.Flag("sensitive");
        }

        algo::SecureString value;
        console::SecretSinkFor sink(value);
        if (const auto given = args.Get("value"))
        {
            value.Append(*given);
        }
        else if (args.Flag("stdin"))
        {
            if (!ctx.GetServices().ReadInputLine(sink))
            {
                throw sdk::Error(sdk::ExitCode::Error, "standard input ended before the value");
            }
        }
        else if (existing && sensitive.has_value())
        {
            vault.SetSensitive(path, selector, *sensitive); // only the mark changes
            return;
        }
        else
        {
            const bool hidden = sensitive.value_or(existing ? existing->sensitive : core::GuessSensitive(selector));
            Ask(ctx.GetConsole(), path, existing ? existing->name : selector, existing, hidden, sink);
        }

        CreateIfMissing(vault, path);
        vault.SetField(path, selector, std::string(value.View()), sensitive);
    }

    /**
     * @brief Ask for a value: hidden and twice for a sensitive one, otherwise in view, starting from the old value.
     */
    static void Ask(console::Console& console, const core::VaultPath& path, std::string_view name,
                    const core::Field* existing, bool hidden, console::SecretSink& out)
    {
        const std::string label = Quote(name) + " of " + console::EscapeControls(path.ToString());
        if (hidden)
        {
            algo::SecureString again;
            console::SecretSinkFor scratch(again);
            console::ReadSecretConfirmed(console, "New value of " + label + ": ", "Again: ", out, scratch);
            return;
        }
        const std::string_view old = existing ? std::string_view(existing->value) : std::string_view();
        std::string typed = old.find('\n') == std::string_view::npos
                                ? console::ReadLine(console, Quote(name) + ": ", old)
                                : console::EditText(console, Quote(name) + ":\n", old);
        out.Append(typed);
        algo::SecureWipe(typed.data(), typed.size());
    }

    /**
     * @brief `edit ENTRY -n [TEXT] [--stdin]`.
     */
    static void SetNote(sdk::Context& ctx, const sdk::Arguments& args, const core::VaultPath& path)
    {
        core::Vault& vault = ctx.EditVault();
        const core::Entry* entry = CheckTarget(vault, path);
        algo::SecureString note;
        console::SecretSinkFor sink(note);
        if (const auto text = args.Get("field"))
        {
            note.Append(*text);
        }
        else if (args.Flag("stdin"))
        {
            ctx.GetServices().ReadInput(sink, kMaxNote);
        }
        else
        {
            std::string typed =
                console::EditText(ctx.GetConsole(), "Note of " + console::EscapeControls(path.ToString()) + ":\n",
                                  entry ? std::string_view(entry->Note()) : std::string_view());
            note.Append(typed);
            algo::SecureWipe(typed.data(), typed.size());
        }
        if (!entry && note.View().empty())
        {
            return; // no note for an entry that does not exist: nothing to create
        }
        CreateIfMissing(vault, path);
        vault.SetNote(path, std::string(note.View()));
    }

    sdk::CommandInfo _info{
        .name = "edit",
        .summary = "Change an entry's fields and its note; a missing entry is created",
        .category = std::string(sdk::category::Entries),
        .aliases = { "mod" },
        .access = sdk::Access::Write,
        .flags = sdk::CommandFlag::EntryScoped,
    };
};

class EditPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "edit", PASH_VERSION, "Change the fields and the note of entries" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    EditCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(EditPlugin)
