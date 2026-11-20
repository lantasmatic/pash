#include "pash/sdk/Command.h"

namespace pash::sdk
{

Invocation::~Invocation() = default;

Access Invocation::Required() const
{
    return Access::None;
}

Command::~Command() = default;

} // namespace pash::sdk
