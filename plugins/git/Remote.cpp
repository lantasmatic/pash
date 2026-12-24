#include "Commands.h"
#include "Repo.h"

#include <pash/sdk/sdk.h>

#include <optional>
#include <string>

namespace pash::plugins::git
{

sdk::ExitCode Remote(sdk::Context& ctx, const sdk::Arguments& args)
{
    std::optional<std::string> url;
    if (const auto given = args.Get("url"))
    {
        url = CheckUrl(*given);
    }
    Repo repo(ctx);
    repo.Require();
    git::Git& git = repo.Git();
    const std::optional<std::string> current = repo.RemoteUrl();
    const std::string name = Quote(repo.Profile().name);

    if (args.Flag("remove"))
    {
        if (!current)
        {
            throw sdk::Error(sdk::ExitCode::Error, "profile " + name + " has no remote");
        }
        git.Run({ .args = { "remote", "remove", std::string(kRemote) }, .out = sdk::ProcessStream::Null });
        Notice(ctx, "removed the remote " + Quote(MaskUrl(*current)));
        return sdk::ExitCode::Ok;
    }
    if (url)
    {
        git.Run({ .args = { "remote", current ? "set-url" : "add", "--", std::string(kRemote), *url },
                  .out = sdk::ProcessStream::Null });
        Notice(ctx,
               "the remote is " + Quote(MaskUrl(*url)) + (current ? " now" : "; share the vault on it with: git sync"));
        return sdk::ExitCode::Ok;
    }
    if (!current)
    {
        throw sdk::Error(sdk::ExitCode::Error, "profile " + name + " has no remote", "set one with: git remote URL");
    }
    ctx.GetConsole().Out() << console::LinkedText{ console::EscapeControls(MaskUrl(*current)) } << '\n';
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
