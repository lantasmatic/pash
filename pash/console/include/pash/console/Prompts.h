/**
 * @file Prompts.h
 * @brief Questions to the user: lines, secrets, confirmations, choices and text.
 */

#pragma once

#include "pash/console/Export.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace pash::console
{

class Console;
class SecretSink;

/**
 * @brief Settings of a hidden prompt.
 */
struct SecretOptions
{
    /// Shown for each character typed, for example U'*'. 0 (the default) shows nothing, as sudo and ssh do,
    /// which does not reveal the length either.
    char32_t mask = 0;
};

/*
 * Every prompt:
 * - reads from the controlling terminal, never from stdin, and draws on it, so it works while stdin and stdout
 *   are pipes (ARCHITECTURE.md §4.5);
 * - hides an active spinner or progress bar while it asks;
 * - throws NoTerminalError if there is no controlling terminal, and InterruptedError when the user presses
 *   Ctrl-C (or Ctrl-D on empty input), after clearing every sink it wrote to;
 * - on a terminal without escape sequences (TERM=dumb), reads a plain line instead, with echo off for secrets.
 *
 * Prompt and question texts are written as they are, colors included: escape untrusted parts (entry names) with
 * EscapeControls().
 */

/**
 * @brief Read a line, starting from `initial` so an existing value can be edited.
 */
PASH_CONSOLE_API std::string ReadLine(Console& console, std::string_view prompt, std::string_view initial = {});

/**
 * @brief Read a secret without showing it. What is typed goes straight into `out`.
 */
PASH_CONSOLE_API void ReadSecret(Console& console, std::string_view prompt, SecretSink& out,
                                 const SecretOptions& options = {});

/**
 * @brief Read a new secret twice, until both entries match.
 * @param out Receives the secret.
 * @param scratch Holds the second entry while it is compared, then is cleared.
 * @param attempts How many times to ask for the pair.
 * @throws Error If the entries never matched; `out` is cleared.
 */
PASH_CONSOLE_API void ReadSecretConfirmed(Console& console, std::string_view prompt, std::string_view confirmPrompt,
                                          SecretSink& out, SecretSink& scratch, int attempts = 3,
                                          const SecretOptions& options = {});

/**
 * @brief Ask a yes-or-no question, answered with a single key: y, n, or Enter for the default.
 */
PASH_CONSOLE_API bool Confirm(Console& console, std::string_view question, bool defaultAnswer = false);

/**
 * @brief Choose one of several options with the arrow keys and Enter, or a digit.
 * @return The index of the chosen option.
 * @throws Error If there are no options.
 */
PASH_CONSOLE_API std::size_t Choose(Console& console, std::string_view question, std::span<const std::string> options,
                                    std::size_t initial = 0);

/**
 * @brief Edit text of several lines in the multi-line area (LineEditor::ReadText()).
 */
PASH_CONSOLE_API std::string EditText(Console& console, std::string_view prompt, std::string_view initial = {});

/**
 * @brief Edit a sensitive text of several lines in view; the result goes into `out` and the value on screen is
 * masked when editing ends.
 */
PASH_CONSOLE_API void EditText(Console& console, std::string_view prompt, std::string_view initial, SecretSink& out);

} // namespace pash::console
