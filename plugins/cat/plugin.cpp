// cat: show an entry's fields (ARCHITECTURE.md §4.6, §12.2).

#include <pash/sdk/sdk.h>

#include <ostream>
#include <string>
#include <vector>

namespace
{

using namespace pash;

class CatCommand final : public sdk::Command
{
public:
    const sdk::CommandInfo& Info() const override
    {
        return _info;
    }

    void Define(sdk::ArgSpec& spec) const override
    {
        spec.Positional("entry", "Entry to show (in a nested shell: its entry)").Kind(sdk::ValueKind::Entry);
        spec.Positional("fields",
                        "Print only these values, one per line and as they are, for scripts. A field is named, or "
                        "given by its position from 0")
            .Kind(sdk::ValueKind::Field)
            .Many();
        spec.Flag("show", "-s,--show", "Show sensitive values too");
        spec.Flag("note", "-n,--note", "Print only the note, as it is").Excludes("fields");
        spec.Setting(
            "cat.results",
            "true or false. In the interactive shell, `cat ENTRY` keeps the first nine fields as $0 to $8, "
            "including sensitive values. Both `cat ENTRY` and `cat -n ENTRY` keep the note as $9 for `clip $9` "
            "or clear $9 if there is no note.",
            "false", sdk::check::Boolean());
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        const core::VaultPath path = sdk::arg::EntryOrScope(ctx, args, "entry");
        const core::Entry& entry = ctx.GetVault().GetEntry(path);
        const bool show = args.Flag("show");
        console::Console& console = ctx.GetConsole();
        std::ostream& out = console.Out();
        const std::vector<std::string>& selectors = args.All("fields");
        // Results only last in the interactive shell, so a one-shot run never reads the setting.
        const bool results =
            selectors.empty() && ctx.GetSession().IsInteractive() && sdk::BoolSetting(ctx, "cat.results", false);
        // Single values are a raw interface for scripts, even with --color always.
        const auto printValue = [&](std::string_view value) {
            if (console.OutIsTerminal())
            {
                out << console::LinkedText{ console::EscapeControls(value, true) };
            }
            else
            {
                out << value;
            }
            out << '\n';
        };
        if (args.Flag("note"))
        {
            const std::string& note = entry.Note();
            if (results)
            {
                sdk::ui::KeepNote(ctx, note);
            }
            if (!note.empty())
            {
                printValue(note);
            }
            return sdk::ExitCode::Ok;
        }
        if (selectors.empty())
        {
            sdk::ui::PrintEntry(ctx, entry, { .show = show, .results = results });
            return sdk::ExitCode::Ok;
        }

        // Every field first, so that nothing is printed if one is missing or masked. A mask would be useless in a
        // script, so a sensitive value needs --show.
        std::vector<const core::Field*> fields;
        for (const std::string& selector : selectors)
        {
            const core::Field& field = entry.GetField(selector);
            if (field.sensitive && !show)
            {
                throw sdk::Error(sdk::ExitCode::Error, "'" + console::EscapeControls(field.name) + "' is sensitive",
                                 "add --show to print it, or copy it with 'clip'");
            }
            fields.push_back(&field);
        }
        for (const core::Field* field : fields)
        {
            printValue(field->value);
        }
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "cat",
        .summary = "Show an entry's fields and note, sensitive values masked unless --show",
        .category = std::string(sdk::category::Entries),
        .aliases = {},
        .access = sdk::Access::Read,
        .flags = sdk::CommandFlag::EntryScoped,
    };
};

class CatPlugin final : public sdk::Plugin
{
public:
    sdk::PluginInfo Info() const override
    {
        return { "cat", PASH_VERSION, "Show the fields and the note of an entry" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        registrar.Add(_command);
    }

private:
    CatCommand _command;
};

} // namespace

PASH_EXPORT_PLUGIN(CatPlugin)
