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
 * @ingroup sdk_api
 */
class PASH_SDK_API Error : public std::runtime_error
{
public:
    /**
     * @param code Command status returned to the caller.
     * @param message What failed, without a command prefix or sensitive values.
     * @param hint Optional action the user can take to fix the problem.
     */
    Error(ExitCode code, const std::string& message, std::string hint = {});
    ~Error() override;

    /// @brief Exit status the dispatcher should report.
    ExitCode Code() const noexcept;

    /// @brief Optional user guidance, borrowed from this error.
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

    /// @brief Access resolved by the dispatcher for this invocation.
    Access Granted() const noexcept;

    /// @brief Access required by the rejected operation.
    Access Requested() const noexcept;

private:
    Access _granted;
    Access _requested;
};

} // namespace pash::sdk
