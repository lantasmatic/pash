#include "Commands.h"
#include "Repo.h"

#include <optional>
#include <string>

namespace pash::plugins::git
{

sdk::ExitCode Commit(sdk::Context& ctx, const sdk::Arguments& args)
{
    Repo repo(ctx);
    (void)repo.RequireCommittable();
    if (repo.Commit(args.Get("message")))
    {
        Notice(ctx, "committed the changes to the vault");
    }
    else
    {
        Notice(ctx, "nothing to commit: the vault is as it was committed");
    }
    return sdk::ExitCode::Ok;
}

} // namespace pash::plugins::git
