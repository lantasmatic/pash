#include "pash/core/Error.h"

namespace pash::core
{

Error::Error(const std::string& message) : std::runtime_error(message)
{
}

Error::~Error() = default;

NotFound::NotFound(const std::string& message) : Error(message)
{
}

NotFound::~NotFound() = default;

} // namespace pash::core
