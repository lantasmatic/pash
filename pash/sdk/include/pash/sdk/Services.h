/**
 * @file Services.h
 * @brief Host services commands can use: the clipboard, standard input and nested shells (ARCHITECTURE.md §9.8).
 * @note Services::RunProcess() (for `git`) arrives with the plugins that need it, in roadmap phase 4.
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Export.h"

#include <pash/core/VaultPath.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace pash::console
{
class SecretSink;
} // namespace pash::console

namespace pash::sdk
{

/**
 * @brief What happened to copied text.
 */
struct ClipboardResult
{
    bool autoClear = false;               ///< Whether the clipboard will be cleared automatically.
    std::chrono::seconds clearAfter{ 0 }; ///< After how long, if autoClear (`clipboard-clear` in pash.conf).
};

/**
 * @brief The system clipboard (ARCHITECTURE.md §4.6).
 */
class PASH_SDK_API Clipboard
{
public:
    virtual ~Clipboard();

    /**
     * @brief Put text on the clipboard, and clear it after `clipboard-clear` seconds if it still holds this text.
     * @details The clearing survives the end of a one-shot pash: a detached helper does it.
     * @throws sdk::Error If no clipboard is available.
     */
    virtual ClipboardResult Copy(std::string_view text) = 0;

    /**
     * @brief Clear the clipboard now, whatever it holds: a one-shot pash cannot know what an earlier one copied.
     * @throws sdk::Error If no clipboard is available.
     */
    virtual void Clear() = 0;
};

/**
 * @brief A nested shell scoped to one entry, for plugins that want one (ARCHITECTURE.md §5.7).
 */
struct NestedShellSpec
{
    /// Shown before each line, e.g. "notes /work/github> ". Plain text: the host escapes control characters.
    std::string prompt;

    /// The entry the nested commands work on when they are given none (sdk::arg::EntryOrScope()).
    core::VaultPath scope;

    /// Only commands that have every one of these flags are offered.
    std::uint32_t filter = CommandFlag::EntryScoped;
};

/**
 * @brief Implemented by the shell.
 */
class PASH_SDK_API Services
{
public:
    virtual ~Services();

    virtual Clipboard& GetClipboard() = 0;

    /**
     * @brief Read the next line of standard input, without its line break, straight into `out`: for `--stdin`.
     * @details Nothing is read past the line, so after `--password-stdin` took the first line, this gets the next.
     * @return False if the input had ended.
     * @throws sdk::Error With ExitCode::Usage if standard input is a terminal: what is typed would be shown.
     */
    virtual bool ReadInputLine(console::SecretSink& out) = 0;

    /**
     * @brief Read the rest of standard input into `out`, lines joined with "\n" and without a final line break: for a
     * text of several lines, such as a note.
     * @throws sdk::Error With ExitCode::Usage if standard input is a terminal, and ExitCode::Error if the input is
     * longer than `limit` bytes.
     */
    virtual void ReadInput(console::SecretSink& out, std::size_t limit) = 0;

    /**
     * @brief Run a nested shell until the user leaves it with `exit`.
     * @details Each nested line goes through the dispatcher like any other, with its own lock. The host releases the
     * lock of the calling command first, so after this returns that command must not touch the vault again: its
     * Context's vault accessors throw. Needs a terminal (CommandFlag::Interactive), and cannot be called from a
     * command with Write access.
     * @return The exit code of the last nested command.
     */
    virtual ExitCode RunNested(const NestedShellSpec& spec) = 0;
};

} // namespace pash::sdk
