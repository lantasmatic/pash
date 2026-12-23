// A plugin whose commands use every access level, for the access-gating tests (ARCHITECTURE.md §5.1).
//
//   test-profile               Profile    prints the profile and whether its vault file exists
//   test-read [GROUP] [--show] Read       prints every node under GROUP, numbers the entries for $N
//   test-write [ENTRY] FIELD V Write      creates the entry if needed and sets the field (ENTRY: the scope)
//   test-cd GROUP              Read       ReplOnly: changes the current group
//   test-fail ENTRY [--throw]  Write      creates the entry, then fails: the change must be rolled back
//   test-greedy                Read       asks for write access anyway: a plugin bug
//   test-confirm               None       Destructive: the host confirms first
//   test-ask                   None       asks Context::Confirm() itself
//   test-repl                  None       ReplOnly
//   test-copy TEXT             None       copies to the clipboard
//   test-nested ENTRY          Read       Interactive: opens a nested shell scoped to ENTRY

#include <pash/sdk/sdk.h>

#include <pash/console/Secret.h>
#include <pash/core/Node.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <ostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace
{

using namespace pash;

sdk::CommandInfo Describe(const char* name, const char* summary, sdk::Access access, std::uint32_t flags = 0)
{
    return {
        .name = name,
        .summary = summary,
        .category = "Testing",
        .aliases = {},
        .access = access,
        .flags = flags,
    };
}

// ---------- test-profile

sdk::ExitCode Profile(sdk::Context& ctx, const sdk::Arguments&)
{
    const sdk::ProfileInfo& profile = ctx.GetProfile();
    std::error_code error;
    ctx.GetConsole().Out() << "profile " << profile.name << ' '
                           << (std::filesystem::exists(profile.vaultFile, error) ? "has a vault" : "has no vault")
                           << '\n';
    return sdk::ExitCode::Ok;
}

// ---------- test-read

void DefineRead(sdk::ArgSpec& spec)
{
    spec.Positional("group", "Group to list").Kind(sdk::ValueKind::Group);
    spec.Flag("show", "--show", "Show sensitive values");
}

sdk::ExitCode Read(sdk::Context& ctx, const sdk::Arguments& args)
{
    sdk::Session& session = ctx.GetSession();
    const core::Vault& vault = ctx.GetVault();
    const core::VaultPath from = session.Resolve(args.GetOr("group", "."));
    const bool show = args.Flag("show");
    std::ostream& out = ctx.GetConsole().Out();

    std::vector<core::VaultPath> results;
    vault.Walk(from, [&](const core::Node& node, std::size_t) {
        if (const core::Entry* entry = node.AsEntry())
        {
            out << '$' << results.size() << ' ' << entry->Path().ToString(); // $0 first, like ls and find
            results.push_back(entry->Path());
            for (const core::Field& field : entry->Fields())
            {
                out << ' ' << field.name << '='
                    << (field.sensitive && !show ? console::Mask(field.value) : field.value);
            }
            out << '\n';
        }
        else if (!node.Path().IsRoot())
        {
            out << node.Path().ToString() << "/\n";
        }
        return core::WalkAction::Continue;
    });
    session.SetPathResults(std::move(results));
    return sdk::ExitCode::Ok;
}

// ---------- test-write

void DefineWrite(sdk::ArgSpec& spec)
{
    // Optional, so inside a nested shell `test-write FIELD VALUE` changes the scope's entry (sdk::arg::EntryOrScope).
    spec.Positional("entry", "Entry to change").Kind(sdk::ValueKind::Entry);
    spec.Positional("field", "Field to set").Kind(sdk::ValueKind::Field).Required();
    spec.Positional("value", "Its value").Required();
}

sdk::ExitCode Write(sdk::Context& ctx, const sdk::Arguments& args)
{
    core::Vault& vault = ctx.EditVault();
    const core::VaultPath entry = sdk::arg::EntryOrScope(ctx, args, "entry");
    if (!vault.Find(entry))
    {
        vault.CreateEntry(entry);
    }
    vault.SetField(entry, *args.Get("field"), std::string(*args.Get("value")));
    return sdk::ExitCode::Ok;
}

// ---------- test-cd

void DefineCd(sdk::ArgSpec& spec)
{
    spec.Positional("group", "Group to go to").Kind(sdk::ValueKind::Group).Required();
}

sdk::ExitCode Cd(sdk::Context& ctx, const sdk::Arguments& args)
{
    sdk::Session& session = ctx.GetSession();
    const core::VaultPath group = session.Resolve(*args.Get("group"));
    (void)ctx.GetVault().GetGroup(group);
    session.SetCwd(group);
    return sdk::ExitCode::Ok;
}

// ---------- test-fail

void DefineFail(sdk::ArgSpec& spec)
{
    spec.Positional("entry", "Entry to create before failing").Kind(sdk::ValueKind::Entry).Required();
    spec.Flag("throw", "--throw", "Throw instead of returning an error");
}

sdk::ExitCode Fail(sdk::Context& ctx, const sdk::Arguments& args)
{
    ctx.EditVault().CreateEntry(ctx.GetSession().Resolve(*args.Get("entry")));
    if (args.Flag("throw"))
    {
        throw std::runtime_error("failed on purpose");
    }
    ctx.GetConsole().Err() << "test-fail: failing on purpose\n";
    return sdk::ExitCode::Error;
}

// ---------- test-greedy

sdk::ExitCode Greedy(sdk::Context& ctx, const sdk::Arguments&)
{
    ctx.EditVault().CreateEntry(core::VaultPath::Parse("/greedy"));
    return sdk::ExitCode::Ok;
}

// ---------- test-confirm, test-ask, test-repl

sdk::ExitCode Confirmed(sdk::Context& ctx, const sdk::Arguments&)
{
    ctx.GetConsole().Out() << "confirmed\n";
    return sdk::ExitCode::Ok;
}

sdk::ExitCode Ask(sdk::Context& ctx, const sdk::Arguments&)
{
    ctx.GetConsole().Out() << (ctx.Confirm("Proceed?") ? "yes" : "no") << '\n';
    return sdk::ExitCode::Ok;
}

sdk::ExitCode Repl(sdk::Context& ctx, const sdk::Arguments&)
{
    ctx.GetConsole().Out() << "in the shell\n";
    return sdk::ExitCode::Ok;
}

// ---------- test-copy

void DefineCopy(sdk::ArgSpec& spec)
{
    spec.Positional("text", "Text to copy").Required();
}

sdk::ExitCode Copy(sdk::Context& ctx, const sdk::Arguments& args)
{
    const sdk::ClipboardResult result = ctx.GetServices().GetClipboard().Copy(*args.Get("text"));
    ctx.GetConsole().Out() << "copied" << (result.autoClear ? ", cleared after " : "")
                           << (result.autoClear ? std::to_string(result.clearAfter.count()) + "s" : "") << '\n';
    return sdk::ExitCode::Ok;
}

// ---------- test-nested

void DefineNested(sdk::ArgSpec& spec)
{
    spec.Positional("entry", "Entry to scope the nested shell to").Kind(sdk::ValueKind::Entry).Required();
}

sdk::ExitCode Nested(sdk::Context& ctx, const sdk::Arguments& args)
{
    const core::VaultPath entry = ctx.GetSession().Resolve(*args.Get("entry"));
    (void)ctx.GetVault().GetEntry(entry); // it must exist
    return ctx.GetServices().RunNested(
        { .prompt = "nested " + entry.ToString() + "> ", .scope = entry, .filter = sdk::CommandFlag::EntryScoped });
}

class VaultPlugin final : public sdk::Plugin
{
public:
    VaultPlugin()
        : _profile(Describe("test-profile", "Show the profile (test plugin)", sdk::Access::Profile), nullptr, &Profile),
          _read(Describe("test-read", "List the vault (test plugin)", sdk::Access::Read, sdk::CommandFlag::EntryScoped),
                &DefineRead, &Read),
          _write(Describe("test-write", "Set a field (test plugin)", sdk::Access::Write, sdk::CommandFlag::EntryScoped),
                 &DefineWrite, &Write),
          _cd(Describe("test-cd", "Change the current group (test plugin)", sdk::Access::Read,
                       sdk::CommandFlag::ReplOnly),
              &DefineCd, &Cd),
          _fail(Describe("test-fail", "Change, then fail (test plugin)", sdk::Access::Write), &DefineFail, &Fail),
          _greedy(Describe("test-greedy", "Use more access than declared (test plugin)", sdk::Access::Read), nullptr,
                  &Greedy),
          _confirm(Describe("test-confirm", "Destructive no-op (test plugin)", sdk::Access::None,
                            sdk::CommandFlag::Destructive),
                   nullptr, &Confirmed),
          _ask(Describe("test-ask", "Ask for a confirmation (test plugin)", sdk::Access::None), nullptr, &Ask),
          _repl(Describe("test-repl", "Interactive-shell only (test plugin)", sdk::Access::None,
                         sdk::CommandFlag::ReplOnly),
                nullptr, &Repl),
          _copy(Describe("test-copy", "Copy text (test plugin)", sdk::Access::None), &DefineCopy, &Copy),
          _nested(Describe("test-nested", "Open a nested shell (test plugin)", sdk::Access::Read,
                           sdk::CommandFlag::Interactive),
                  &DefineNested, &Nested)
    {
    }

    sdk::PluginInfo Info() const override
    {
        return { "test-vault", "1.0.0", "Test plugin for access levels" };
    }

    void Register(sdk::Registrar& registrar) override
    {
        for (const sdk::Command* command :
             { &_profile, &_read, &_write, &_cd, &_fail, &_greedy, &_confirm, &_ask, &_repl, &_copy, &_nested })
        {
            registrar.Add(*command);
        }
    }

private:
    sdk::SimpleCommand _profile;
    sdk::SimpleCommand _read;
    sdk::SimpleCommand _write;
    sdk::SimpleCommand _cd;
    sdk::SimpleCommand _fail;
    sdk::SimpleCommand _greedy;
    sdk::SimpleCommand _confirm;
    sdk::SimpleCommand _ask;
    sdk::SimpleCommand _repl;
    sdk::SimpleCommand _copy;
    sdk::SimpleCommand _nested;
};

} // namespace

PASH_EXPORT_PLUGIN(VaultPlugin)
