// clip: copy a field, a result or some text to the clipboard (ARCHITECTURE.md §4.6).

#include "ContextImpl.h"
#include "SessionImpl.h"
#include "builtins/Commands.h"

#include <pash/algo/SecureString.h>

#include <pash/core/Node.h>
#include <pash/core/Vault.h>
#include <pash/sdk/sdk.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace pash::shell::builtins
{

using sdk::ExitCode;

ClipCommand::ClipCommand()
    : BuiltinCommand("clip", category::Secrets, "Copy a field to the clipboard, which is cleared after a while",
                     { "copy", "cp" }, sdk::Access::None, sdk::CommandFlag::EntryScoped)
{
}

void ClipCommand::Define(sdk::ArgSpec& spec) const
{
    spec.Positional("entry", "Entry to copy from (in a nested shell: its entry)").Kind(sdk::ValueKind::Entry);
    spec.Positional("field", "Field to copy (default: the first sensitive field)").Kind(sdk::ValueKind::Field);
    spec.Option("result", "-r,--result", "Copy result $N, such as a password from 'generate'")
        .Integer(0, static_cast<std::int64_t>(sdk::kResultCount) - 1)
        .Placeholder("N")
        .Excludes("entry")
        .Excludes("field")
        .Excludes("text")
        .Excludes("clear");
    spec.Option("text", "-t,--text", "Copy this text instead. It stays in the shell history: not for secrets")
        .Placeholder("TEXT")
        .Excludes("entry")
        .Excludes("field")
        .Excludes("clear");
    spec.Flag("clear", "-c,--clear", "Clear the clipboard now").Excludes("entry").Excludes("field");
}

sdk::Access ClipCommand::Required(const sdk::Arguments& args) const
{
    return args.Has("text") || args.Has("result") || args.Flag("clear") ? sdk::Access::None : sdk::Access::Read;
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
    else if (const auto n = args.GetInteger("result"))
    {
        // Straight from the session: the value never goes through the command line.
        const SessionImpl& session = ContextImpl::From(ctx).GetSessionImpl();
        const auto index = static_cast<std::size_t>(*n);
        const std::string name = "$" + std::to_string(index);
        const algo::SecureString* value = session.ResultValue(index);
        if (!value)
        {
            if (session.ResultGone(index))
            {
                throw sdk::Error(ExitCode::Error, "result " + name + " is gone");
            }
            if (session.ResultPath(index))
            {
                throw sdk::Error(ExitCode::Error, name + " is a path, not a value",
                                 "copy a field of an entry with 'clip " + name + " [FIELD]'");
            }
            throw sdk::Error(ExitCode::Error, "no result " + name, "'generate' keeps its passwords as $0 to $9");
        }
        result = clipboard.Copy(value->View());
        what = name;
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
