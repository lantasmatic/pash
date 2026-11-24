#include "pash/sdk/Command.h"

namespace pash::sdk
{

Command::~Command() = default;

void Command::Define(ArgSpec&) const
{
}

Access Command::Required(const Arguments&) const
{
    return Access::None;
}

std::uint32_t Command::Flags(const Arguments&) const
{
    return CommandFlag::None;
}

} // namespace pash::sdk
