#include "pash/core/Error.h"

namespace pash::core
{

namespace
{

std::string WithLine(const std::string& message, std::size_t line)
{
    return line == 0 ? message : "line " + std::to_string(line) + ": " + message;
}

std::string WithCode(const std::string& message, std::error_code code)
{
    return code ? message + ": " + code.message() : message;
}

} // namespace

Error::Error(const std::string& message) : std::runtime_error(message)
{
}

Error::~Error() = default;

#define PASH_CORE_DEFINE_ERROR(Type, Base)                                                                             \
    Type::Type(const std::string& message) : Base(message)                                                             \
    {                                                                                                                  \
    }                                                                                                                  \
    Type::~Type() = default;

PASH_CORE_DEFINE_ERROR(NotFound, Error)
PASH_CORE_DEFINE_ERROR(AlreadyExists, Error)
PASH_CORE_DEFINE_ERROR(InvalidName, Error)
PASH_CORE_DEFINE_ERROR(InvalidValue, Error)
PASH_CORE_DEFINE_ERROR(NotAGroup, Error)
PASH_CORE_DEFINE_ERROR(NotAnEntry, Error)
PASH_CORE_DEFINE_ERROR(NotEmpty, Error)
PASH_CORE_DEFINE_ERROR(InvalidOperation, Error)
PASH_CORE_DEFINE_ERROR(AuthError, Error)
PASH_CORE_DEFINE_ERROR(BusyError, Error)
PASH_CORE_DEFINE_ERROR(ConflictError, BusyError)

#undef PASH_CORE_DEFINE_ERROR

FormatError::FormatError(const std::string& message, std::size_t line) : Error(WithLine(message, line)), _line(line)
{
}

FormatError::~FormatError() = default;

std::size_t FormatError::Line() const noexcept
{
    return _line;
}

IoError::IoError(const std::string& message, std::error_code code) : Error(WithCode(message, code)), _code(code)
{
}

IoError::~IoError() = default;

std::error_code IoError::Code() const noexcept
{
    return _code;
}

} // namespace pash::core
