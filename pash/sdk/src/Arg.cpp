#include "pash/sdk/Arg.h"

#include "pash/sdk/Context.h"
#include "pash/sdk/Error.h"

#include <cctype>
#include <string>

namespace pash::sdk::arg
{

core::VaultPath EntryOrScope(Context& ctx, const Arguments& args, std::string_view name)
{
    Session& session = ctx.GetSession();
    if (const auto given = args.Get(name))
    {
        return session.Resolve(*given);
    }
    if (auto scope = session.Scope())
    {
        return *scope;
    }

    std::string placeholder(name);
    for (char& c : placeholder)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    throw Error(ExitCode::Usage, "missing " + placeholder, "name an entry, or run the command inside 'edit'");
}

} // namespace pash::sdk::arg
