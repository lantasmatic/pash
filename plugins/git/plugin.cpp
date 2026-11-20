#include "plugin.h"

#include <string>
#include <vector>

namespace pash::plugins::git
{

namespace
{

class GitInvocation final : public sdk::Invocation
{
public:
    void Define(CLI::App& app) override
    {
        // Everything after `git` belongs to git itself.
        app.prefix_command();
        app.callback([this, &app] { _arguments = app.remaining(); });
    }

    sdk::ExitCode Run(sdk::Context&) override
    {
        // Roadmap phase 4: run `git` with _arguments in the profile directory through Services::RunProcess (argv
        // passed as-is, never through a shell), and write .gitignore/.gitattributes on `git init`.
        throw sdk::Error(sdk::ExitCode::Error, "not implemented yet");
    }

private:
    std::vector<std::string> _arguments;
};

} // namespace

const sdk::CommandInfo& GitCommand::Info() const
{
    return _info;
}

std::unique_ptr<sdk::Invocation> GitCommand::NewInvocation() const
{
    return std::make_unique<GitInvocation>();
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
