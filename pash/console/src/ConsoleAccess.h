/**
 * @file ConsoleAccess.h
 * @brief Private access to the Console, for the prompts and status widgets of this library.
 */

#pragma once

#include "pash/console/ConsoleIO.h"

namespace pash::console::detail
{

/**
 * @brief Something drawn on the terminal's last line while a command works: a spinner or a progress bar.
 * @details Prompts hide it while they ask, then show it again.
 */
class StatusWidget
{
public:
    virtual void Hide() noexcept = 0;
    virtual void Show() noexcept = 0;

protected:
    ~StatusWidget() = default;
};

struct ConsoleAccess
{
    static StatusWidget* Status(Console& console) noexcept;

    /**
     * @brief Register the active widget, or clear it with nullptr.
     * @return False if another widget is already active.
     */
    static bool SetStatus(Console& console, StatusWidget* widget) noexcept;

    static void ClearStatus(Console& console, StatusWidget* widget) noexcept;
};

/**
 * @brief Hides the active status widget for the lifetime of a prompt, and flushes the console's streams.
 */
class StatusPause
{
public:
    explicit StatusPause(Console& console);
    ~StatusPause();

    StatusPause(const StatusPause&) = delete;
    StatusPause& operator=(const StatusPause&) = delete;

private:
    StatusWidget* _widget;
};

} // namespace pash::console::detail
