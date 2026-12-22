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

namespace
{

#define THUNK(EXPR) [&]() -> decltype(auto) { return EXPR; }

/// @brief Tries to execute the first function, and if it fails, executes the second function.
/// @tparam T The type of the value to return.
/// @tparam F1 The type of the first function.
/// @tparam F2 The type of the second function.
/// @param first The first function to try.
/// @param second The second function to try if the first fails.
/// @return The value returned by the first function, or the value returned by the second function if the first fails.
template <typename T, typename F1, typename F2>
std::optional<T> Or(F1&& first, F2&& second)
{
    if (const auto value = first())
    {
        return value;
    }
    return second();
}

} // namespace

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
    spec.Positional("text", "Copy the given text into the clipboard, may use $N results")
        .Kind(sdk::ValueKind::Text)
        .Excludes("entry")
        .Excludes("field");
    spec.Option("entry", "-e,--entry", "Copy a field of this entry")
        .Kind(sdk::ValueKind::Entry)
        .Excludes("text")
        .Excludes("clear");
    spec.Option("field", "-f,--field", "Copy this field of the entry")
        .Kind(sdk::ValueKind::Field)
        .Excludes("text")
        .Excludes("clear");
    spec.Flag("clear", "-c,--clear", "Clear the clipboard now").Excludes("text").Excludes("entry").Excludes("field");
}

sdk::Access ClipCommand::Required(const sdk::Arguments& args) const
{
    return (args.Has("entry") || args.Has("field")) ? sdk::Access::Read : sdk::Access::None;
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
    else if (args.Has("entry"))
    {
        // if entry not given, will throw an error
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
    else
    {
        throw sdk::Error(ExitCode::Usage, "no text or entry specified", "provide some text to copy: clip TEXT");
    }

    Notice(ctx,
           "copied " + what +
               (result.autoClear ? "; the clipboard is cleared in " + std::to_string(result.clearAfter.count()) + " s"
                                 : "; the clipboard will not be cleared automatically"));
    return ExitCode::Ok;
}

} // namespace pash::shell::builtins
