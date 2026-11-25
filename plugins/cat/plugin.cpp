// cat: show an entry's fields (ARCHITECTURE.md §4.6, §12.2).

#include <pash/console/Text.h>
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
        spec.Positional("entry", "Entry to show (inside 'edit': its entry)").Kind(sdk::ValueKind::Entry);
        spec.Positional("fields", "Print only these values, one per line and as they are, for scripts")
            .Kind(sdk::ValueKind::Field)
            .Many();
        spec.Flag("show", "-s,--show", "Show sensitive values too");
    }

    sdk::ExitCode Run(sdk::Context& ctx, const sdk::Arguments& args) const override
    {
        const core::VaultPath path = sdk::arg::EntryOrScope(ctx, args, "entry");
        const core::Entry& entry = ctx.GetVault().GetEntry(path);
        const bool show = args.Flag("show");
        const std::vector<std::string>& selectors = args.All("fields");
        if (selectors.empty())
        {
            sdk::ui::PrintEntry(ctx, entry, show);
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
        console::Console& console = ctx.GetConsole();
        std::ostream& out = console.Out();
        for (const core::Field* field : fields)
        {
            // As they are for a pipe; on a terminal, no value may drive it.
            out << (console.OutIsTerminal() ? console::EscapeControls(field->value, true) : field->value) << '\n';
        }
        return sdk::ExitCode::Ok;
    }

private:
    sdk::CommandInfo _info{
        .name = "cat",
        .summary = "Show an entry's fields, sensitive ones masked unless --show",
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
        return { "cat", PASH_VERSION, "Show the fields of an entry" };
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
