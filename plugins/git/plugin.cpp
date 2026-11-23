#include "plugin.h"

namespace pash::plugins::git
{

const sdk::CommandInfo& GitCommand::Info() const
{
    return _info;
}

void GitCommand::Define(sdk::ArgSpec& spec) const
{
    // Everything after `git` belongs to git itself, unknown options included.
    spec.Rest("args", "Arguments passed to git");
}

sdk::ExitCode GitCommand::Run(sdk::Context&, const sdk::Arguments&) const
{
    // Roadmap phase 4: run `git` with args.All("args") in the profile directory through Services::RunProcess (argv
    // passed as-is, never through a shell), and write .gitignore/.gitattributes on `git init`.
    throw sdk::Error(sdk::ExitCode::Error, "not implemented yet");
}

sdk::PluginInfo GitPlugin::Info() const
{
    return { "git", PASH_VERSION, "Git sync of the encrypted vault" };
}

void GitPlugin::Register(sdk::Registrar& registrar)
{
    registrar.Add(_command);
}

} // namespace pash::plugins::git

PASH_EXPORT_PLUGIN(pash::plugins::git::GitPlugin)
