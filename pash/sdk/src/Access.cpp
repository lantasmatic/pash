#include "pash/sdk/Access.h"

namespace pash::sdk
{

std::string_view ToString(Access access) noexcept
{
    switch (access)
    {
    case Access::None:
        return "none";
    case Access::Profile:
        return "profile";
    case Access::Read:
        return "read";
    case Access::Write:
        return "write";
    }
    return "unknown";
}

} // namespace pash::sdk
