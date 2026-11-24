/**
 * @file DispatchMode.h
 * @brief How a command line reaches the dispatcher: one-shot, a REPL line, or a line of a nested shell.
 */

#pragma once

#include <cstdint>

namespace pash::shell
{

/**
 * @brief How a command line reaches the dispatcher.
 */
struct DispatchMode
{
    enum class Kind : std::uint8_t
    {
        OneShot, ///< `pash CMD ARGS...`: the session is locked (key and vault wiped) when the command ends.
        Repl,    ///< A line of the interactive shell.
        Nested,  ///< A line of a nested shell (`edit`): only commands with every `filter` flag are offered.
    };

    Kind kind = Kind::OneShot;
    std::uint32_t filter = 0;

    bool Interactive() const noexcept
    {
        return kind != Kind::OneShot;
    }

    static DispatchMode OneShot() noexcept
    {
        return { Kind::OneShot, 0 };
    }

    static DispatchMode Repl() noexcept
    {
        return { Kind::Repl, 0 };
    }

    static DispatchMode Nested(std::uint32_t filter) noexcept
    {
        return { Kind::Nested, filter };
    }
};

} // namespace pash::shell
