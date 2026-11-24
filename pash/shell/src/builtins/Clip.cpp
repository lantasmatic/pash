// clip: copy a field, or some text, to the clipboard (ARCHITECTURE.md §4.6).

#include "builtins/Commands.h"

#include <pash/core/Node.h>
#include <pash/core/Vault.h>
#include <pash/sdk/sdk.h>

#include <string>

namespace pash::shell::builtins
{

using sdk::ExitCode;

ClipCommand::ClipCommand()
    : BuiltinCommand("clip", category::Secrets, "Copy a field to the clipboard, which is cleared after a while",
                     { "copy" }, sdk::Access::None, sdk::CommandFlag::EntryScoped)
{
}

void ClipCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("entry", "Entry to copy from (inside 'edit': its entry)").Kind(sdk::ValueKind::Entry);
    spec.Positional("field", "Field to copy (default: the first sensitive field)").Kind(sdk::ValueKind::Field);
    spec.Option("text", "-t,--text", "Copy this text instead. It stays in the shell history: not for secrets")
        .Placeholder("TEXT")
        .Excludes("entry")
        .Excludes("field")
        .Excludes("clear");
    spec.Flag("clear", "-c,--clear", "Clear the clipboard now").Excludes("entry").Excludes("field");
}

sdk::Access ClipCommand::Required(const sdk::Arguments& args) const
{
    return args.Has("text") || args.Flag("clear") ? sdk::Access::None : sdk::Access::Read;
}

ExitCode ClipCommand::Run(sdk::Context& ctx, const sdk::Arguments& args) const
{
    sdk::Clipboard& clipboard = ctx.GetServices().GetClipboard();
    if (args.Flag("clear"))
    {
        clipboard.Clear();
        Notice(ctx, "cleared the clipboard");
        return ExitCode::Ok;
    }

    std::string what;
    sdk::ClipboardResult result;
    if (const auto text = args.Get("text"))
    {
        result = clipboard.Copy(*text);
        what = "the text";
    }
    else
    {
        const core::VaultPath path = sdk::arg::EntryOrScope(ctx, args, "entry");
        const core::Entry& entry = ctx.GetVault().GetEntry(path);
        const core::Field* field = nullptr;
        if (const auto selector = args.Get("field"))
        {
            field = &entry.GetField(*selector);
        }
        else
        {
            for (const core::Field& candidate : entry.Fields())
            {
                if (candidate.sensitive)
                {
                    field = &candidate;
                    break;
                }
            }
        }
        if (!field)
        {
            throw sdk::Error(ExitCode::Error, "'" + path.ToString() + "' has no sensitive field",
                             "name the field to copy: clip " + path.ToString() + " FIELD");
        }
        result = clipboard.Copy(field->value);
        what = "'" + field->name + "' of " + path.ToString();
    }

    Notice(ctx,
           "copied " + what +
               (result.autoClear ? "; the clipboard is cleared in " + std::to_string(result.clearAfter.count()) + " s"
                                 : "; the clipboard will not be cleared automatically"));
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
