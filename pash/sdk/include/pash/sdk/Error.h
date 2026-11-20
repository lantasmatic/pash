/**
 * @file Error.h
 * @brief Errors commands throw to report failures to the user.
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Export.h"

#include <stdexcept>
#include <string>

namespace pash::sdk
{

/**
 * @brief A failure with an exit code and an optional hint.
 * @details The dispatcher prints it as "pash: <cmd>: <message>", followed by "hint: <hint>" if there is one, and exits
 * with Code().
 */
class PASH_SDK_API Error : public std::runtime_error
{
public:
    Error(ExitCode code, const std::string& message, std::string hint = {});
    ~Error() override;

    ExitCode Code() const noexcept;

    const std::string& Hint() const noexcept;

private:
    ExitCode _code;
    std::string _hint;
};

/**
 * @brief A command asked the Context for more than it was granted.
 * @details This is a bug in the plugin: the command declared a lower access level than it uses.
 */
class PASH_SDK_API AccessDenied : public Error
{
public:
    AccessDenied(Access granted, Access requested);
    ~AccessDenied() override;

    Access Granted() const noexcept;

    Access Requested() const noexcept;

private:
    Access _granted;
    Access _requested;
};

} // namespace pash::sdk
