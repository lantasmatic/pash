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

} // namespace pash::sdk
