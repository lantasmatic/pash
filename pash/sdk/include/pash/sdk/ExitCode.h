/**
 * @file ExitCode.h
 * @brief Process exit codes (ARCHITECTURE.md §4.4).
 */

#pragma once

namespace pash::sdk
{

/**
 * @brief The exit status of a command, and of a one-shot pash invocation.
 * @ingroup sdk_api
 */
enum class ExitCode : int
{
    Ok = 0,               ///< Success.
    Error = 1,            ///< The command failed.
    Usage = 2,            ///< Bad arguments or unknown command.
    AuthFailed = 3,       ///< Wrong master password.
    NeedsInteraction = 4, ///< A password or confirmation is needed, but there is no terminal or password source.
    Busy = 5,             ///< The vault is locked by another process or changed on disk.
    Interrupted = 130,    ///< Ctrl-C.
};

} // namespace pash::sdk
