/**
 * @file Error.h
 * @brief Errors thrown by the console library.
 */

#pragma once

#include "pash/console/Export.h"

#include <stdexcept>
#include <string>

namespace pash::console
{

/**
 * @brief A console failure, for example a terminal that cannot be switched to raw mode.
 * @details Thrown across library boundaries, so it is exported and has an out-of-line destructor (ARCHITECTURE.md
 * §9.1). The shell reports it as a failure of the command (exit code 1).
 */
class PASH_CONSOLE_API Error : public std::runtime_error
{
public:
    explicit Error(const std::string& message);
    ~Error() override;
};

/**
 * @brief The user cancelled a prompt with Ctrl-C, or ended its input with Ctrl-D.
 * @details The shell maps it to exit code 130. Every secret sink the prompt wrote to has been cleared.
 */
class PASH_CONSOLE_API InterruptedError : public Error
{
public:
    InterruptedError();
    ~InterruptedError() override;
};

/**
 * @brief A prompt needs a controlling terminal and there is none (cron, CI, a detached process).
 * @details The shell maps it to exit code 4 (NeedsInteraction).
 */
class PASH_CONSOLE_API NoTerminalError : public Error
{
public:
    NoTerminalError();

    /**
     * @param reason Why no terminal is available, appended to the message.
     */
    explicit NoTerminalError(const std::string& reason);

    ~NoTerminalError() override;
};

/**
 * @brief Nothing was typed at a prompt for as long as it was allowed to wait (PromptOptions::timeout).
 * @details Every secret sink the prompt wrote to has been cleared.
 */
class PASH_CONSOLE_API TimeoutError : public Error
{
public:
    TimeoutError();
    ~TimeoutError() override;
};

} // namespace pash::console
