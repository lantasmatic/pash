#include "pash/sdk/Error.h"

#include <string>
#include <utility>

namespace pash::sdk
{

Error::Error(ExitCode code, const std::string& message, std::string hint)
    : std::runtime_error(message), _code(code), _hint(std::move(hint))
{
}

Error::~Error() = default;

ExitCode Error::Code() const noexcept
{
    return _code;
}

const std::string& Error::Hint() const noexcept
{
    return _hint;
}

AccessDenied::AccessDenied(Access granted, Access requested)
    : Error(ExitCode::Error, "internal error: the command requested '" + std::string(ToString(requested)) +
                                 "' access but declared only '" + std::string(ToString(granted)) + "'"),
      _granted(granted), _requested(requested)
{
}

AccessDenied::~AccessDenied() = default;

Access AccessDenied::Granted() const noexcept
{
    return _granted;
}

Access AccessDenied::Requested() const noexcept
{
    return _requested;
}

} // namespace pash::sdk
