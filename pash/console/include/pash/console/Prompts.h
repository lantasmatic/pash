/**
 * @file Prompts.h
 * @brief Questions to the user: lines, secrets, confirmations, choices and text.
 */

#pragma once

#include "pash/console/Export.h"

#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace pash::console
{

class Console;
class SecretSink;

/**
 * @brief Settings every prompt takes.
 * @ingroup console_api
 */
struct PromptOptions
{
    /// Give up after this long without a key, with TimeoutError: a form that times out like the shell's auto-lock.
    std::optional<std::chrono::milliseconds> timeout;

    /// Erase the prompt when it ends, rather than leave it on the screen: for prompts asked in place of a form
    /// (ListView::Suspend()). The prompt must be one line.
    bool transient = false;
};

/**
 * @brief Settings of a hidden prompt.
 * @ingroup console_api
 */
struct SecretOptions
{
    /// Shown for each character typed, so the user sees that the keys arrive. 0 shows nothing, as sudo and ssh do,
    /// which does not reveal the length either.
    char32_t mask = U'*';

    std::optional<std::chrono::milliseconds> timeout; ///< As PromptOptions::timeout.
    bool transient = false;                           ///< As PromptOptions::transient.
};

/*
 * Every prompt:
 * - reads from the controlling terminal, never from stdin, and draws on it, so it works while stdin and stdout
 *   are pipes (ARCHITECTURE.md §4.5);
 * - hides an active spinner or progress bar while it asks;
 * - throws NoTerminalError if there is no controlling terminal, and InterruptedError when the user presses
 *   Ctrl-C (or Ctrl-D on empty input), after clearing every sink it wrote to;
 * - throws TimeoutError after its timeout without a key, if it has one;
 * - on a terminal without escape sequences (TERM=dumb), reads a plain line instead, with echo off for secrets (and
 *   neither times out nor erases itself).
 *
 * Prompt and question texts are written as they are, colors included: escape untrusted parts (entry names) with
 * EscapeControls().
 */

/**
 * @brief Read a line, starting from `initial` so an existing value can be edited.
 */
PASH_CONSOLE_API std::string ReadLine(Console& console, std::string_view prompt, std::string_view initial = {},
                                      const PromptOptions& options = {});

/**
 * @ingroup console_api
 * @brief Read a secret without showing it. What is typed goes straight into `out`.
 */
PASH_CONSOLE_API void ReadSecret(Console& console, std::string_view prompt, SecretSink& out,
                                 const SecretOptions& options = {});

/**
 * @brief Read a new secret twice, until both entries match.
 * @param console The terminal to read from and draw on.
 * @param prompt Shown when the secret is first asked.
 * @param confirmPrompt Shown when it is asked again for confirmation.
 * @param out Receives the secret.
 * @param scratch Holds the second entry while it is compared, then is cleared.
 * @param attempts How many times to ask for the pair.
 * @param options How the prompt behaves (timeouts, plain line on TERM=dumb).
 * @throws Error If the entries never matched; `out` is cleared.
 */
PASH_CONSOLE_API void ReadSecretConfirmed(Console& console, std::string_view prompt, std::string_view confirmPrompt,
                                          SecretSink& out, SecretSink& scratch, int attempts = 3,
                                          const SecretOptions& options = {});

/**
 * @brief Ask a yes-or-no question, answered with a single key: y, n, or Enter for the default.
 */
PASH_CONSOLE_API bool Confirm(Console& console, std::string_view question, bool defaultAnswer = false,
                              const PromptOptions& options = {});

/**
 * @brief Choose one of several options with the arrow keys and Enter, or a digit.
 * @return The index of the chosen option.
 * @throws Error If there are no options.
 */
PASH_CONSOLE_API std::size_t Choose(Console& console, std::string_view question, std::span<const std::string> options,
                                    std::size_t initial = 0, const PromptOptions& prompt = {});

/**
 * @brief Edit text of several lines in the multi-line area (LineEditor::ReadText()).
 */
PASH_CONSOLE_API std::string EditText(Console& console, std::string_view prompt, std::string_view initial = {},
                                      const PromptOptions& options = {});

/**
 * @brief Edit a sensitive text of several lines in view; the result goes into `out` and the value on screen is
 * masked when editing ends.
 */
PASH_CONSOLE_API void EditText(Console& console, std::string_view prompt, std::string_view initial, SecretSink& out,
                               const PromptOptions& options = {});

} // namespace pash::console
