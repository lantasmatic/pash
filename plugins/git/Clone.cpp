#include "Commands.h"
#include "Repo.h"

#include <pash/core/Error.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::plugins::git
{

namespace
{

/// The profile a URL names when none is given: its last part without `.git`, as git names the directory.
std::string NameFromUrl(std::string_view url)
{
    while (!url.empty() && (url.back() == '/' || url.back() == '\\'))
    {
        url.remove_suffix(1);
    }
    if (const std::size_t cut = url.find_last_of("/\\:"); cut != std::string_view::npos)
    {
        url.remove_prefix(cut + 1);
    }
    if (url.ends_with(".git"))
    {
        url.remove_suffix(4);
    }
    return std::string(url);
}

/**
 * @brief The branch to check out when the remote's HEAD names none that exists, as with a bare repository made
 * without configuration, whose HEAD names `master` while pash pushes `main`: the only branch, else `main`.
 */
std::string PickBranch(git::Git& git)
{
    const std::string listed =
        git.Query({ "for-each-ref", "--format=%(refname:strip=3)", "refs/remotes/" + std::string(kRemote) + "/" });
    std::vector<std::string> branches;
    for (std::size_t at = 0; at < listed.size();)
    {
        const std::size_t end = std::min(listed.find('\n', at), listed.size());
        const std::string branch = listed.substr(at, end - at);
        if (!branch.empty() && branch != "HEAD")
        {
            branches.push_back(branch);
        }
        at = end + 1;
    }
    if (branches.empty())
    {
        throw sdk::Error(sdk::ExitCode::Error, "the remote holds no vault yet",
                         "share one there from the device that has it: git remote URL, then git sync");
    }
    if (branches.size() == 1)
    {
        return branches.front();
    }
    if (std::find(branches.begin(), branches.end(), "main") != branches.end())
    {
        return "main";
    }
    throw sdk::Error(sdk::ExitCode::Error, "the remote has several branches, and its HEAD names none of them",
                     "point its HEAD at the vault's branch, with git on the remote");
}

} // namespace

sdk::ExitCode Clone(sdk::Context& ctx, const sdk::Arguments& args)
{
    const std::string url = CheckUrl(*args.Get("url"));
    const std::optional<std::string_view> given = args.Get("profile");
    const std::string name = given ? std::string(*given) : NameFromUrl(url);

    // Put together where no pash process looks; nothing of it is left if anything below fails.
    std::unique_ptr<sdk::ProfileDraft> draft;
    try
    {
        draft = ctx.GetServices().DraftProfile(name);
    }
    catch (const core::InvalidName& e)
    {
        if (given)
        {
            throw;
        }
        throw sdk::Error(sdk::ExitCode::Usage, std::string("the URL does not end in a profile name: ") + e.what(),
                         "give one: git clone URL PROFILE");
    }

    // There is no repository yet: -C alone, so git records nothing about where it was made. No checkout yet either:
    // the vault is checked first, and the attributes that keep git from converting it are written first.
    Git here(ctx, draft->Directory(), Scope::Directory, std::nullopt);
    std::vector<std::string> clone = { "clone", "--no-checkout", "--no-recurse-submodules", "--origin",
                                       std::string(kRemote) };
    if (here.Quiet())
    {
        clone.emplace_back("-q");
    }
    clone.insert(clone.end(), { "--", url, PathText(draft->Directory()) });
    here.Run({ .args = clone, .out = sdk::ProcessStream::Inherit });

    Repo repo(ctx, sdk::ProfileInfo{ name, draft->Directory(), draft->Directory() / std::string(kVaultName) });
    repo.WriteInfoAttributes();
    git::Git& git = repo.Git();
    if (repo.HasCommits())
    {
        const std::string branch = repo.Branch();
        repo.CheckVaultIn("HEAD", Repo::RemoteName(branch));
        git.Run({ .args = { "checkout", "-q", "-f", branch }, .out = sdk::ProcessStream::Null });
    }
    else
    {
        const std::string branch = PickBranch(git);
        repo.CheckVaultIn(Repo::RemoteRef(branch), Repo::RemoteName(branch));
        git.Run({ .args = { "checkout", "-q", "-b", branch, "--track", Repo::RemoteName(branch) },
                  .out = sdk::ProcessStream::Null });
    }

    const sdk::ProfileInfo profile = draft->Publish();
    Notice(ctx, "cloned profile " + Quote(profile.name) + " from " + Quote(MaskUrl(url)));
    Notice(ctx, ctx.GetSession().IsInteractive() ? "use it with: profile use " + profile.name
                                                 : "use it with: pash -u " + profile.name + " ls");
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
