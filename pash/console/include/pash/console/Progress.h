/**
 * @file Progress.h
 * @brief A spinner for work of unknown length and a progress bar for work that can be counted.
 */

#pragma once

#include "pash/console/Export.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace pash::console
{

class Console;

/**
 * @brief Settings of a Spinner.
 */
struct SpinnerOptions
{
    std::chrono::milliseconds interval{ 80 }; ///< Time between frames.
};

/**
 * @brief An animated "working…" line on stderr, for work of unknown length such as deriving a key.
 * @details
 * - Drawn on a thread of its own, only when stderr is a terminal; otherwise it draws nothing and Succeed(),
 *   Fail() and Println() write plain lines to Console::Err(), so logs still show the outcome.
 * - While it runs, write through Println(), not to Err() directly. Prompts hide it while they ask.
 * - The cursor is hidden while it runs and shown again when it stops, also if the process is killed.
 * - Stops, and erases its line, when destroyed.
 */
class PASH_CONSOLE_API Spinner
{
public:
    Spinner(Console& console, std::string message, SpinnerOptions options = {});
    ~Spinner();

    Spinner(const Spinner&) = delete;
    Spinner& operator=(const Spinner&) = delete;

    /**
     * @brief Change the text after the spinner.
     */
    void SetMessage(std::string message);

    /**
     * @brief Print a line above the spinner.
     */
    void Println(std::string_view line);

    /**
     * @brief Stop and leave a line marked as done.
     */
    void Succeed(std::string_view text);

    /**
     * @brief Stop and leave a line marked as failed.
     */
    void Fail(std::string_view text);

    /**
     * @brief Stop and erase the line.
     */
    void Stop();

    /**
     * @brief Whether the spinner is drawing on the terminal.
     */
    bool Active() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

/**
 * @brief Settings of a ProgressBar.
 */
struct ProgressOptions
{
    std::size_t maxBarWidth = 40; ///< Cells of the bar itself; it shrinks on narrow terminals.
};

/**
 * @brief A progress bar on stderr: `label [██████▌         ]  42%`.
 * @details Drawn only when stderr is a terminal, and redrawn only when what it shows changes, so Update() may be
 * called often. Fits the window, re-read on every redraw. Prompts hide it while they ask.
 */
class PASH_CONSOLE_API ProgressBar
{
public:
    ProgressBar(Console& console, std::string label, std::uint64_t total, ProgressOptions options = {});
    ~ProgressBar();

    ProgressBar(const ProgressBar&) = delete;
    ProgressBar& operator=(const ProgressBar&) = delete;

    /**
     * @brief Set how much is done, out of the total.
     */
    void Update(std::uint64_t done);

    /**
     * @brief Add to how much is done.
     */
    void Advance(std::uint64_t amount = 1);

    void SetLabel(std::string label);

    void SetTotal(std::uint64_t total);

    /**
     * @brief Erase the bar, and leave `text` in its place if it is not empty.
     */
    void Finish(std::string_view text = {});

    bool Active() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace pash::console
