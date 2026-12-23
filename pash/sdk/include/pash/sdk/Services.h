/**
 * @file Services.h
 * @brief Host services commands can use: the clipboard, standard input, other programs and nested shells
 * (ARCHITECTURE.md §9.8).
 */

#pragma once

#include "pash/sdk/Access.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Export.h"
#include "pash/sdk/Profile.h"

#include <pash/core/VaultPath.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    std::chrono::seconds clearAfter{ 0 }; ///< After how long, if autoClear (`clipboard-clear` in .pash.conf).
};

/**
 * @brief The system clipboard (ARCHITECTURE.md §4.6).
 * @ingroup sdk_api
 */
class PASH_SDK_API Clipboard
{
public:
    virtual ~Clipboard();

    /**
     * @brief Put text on the clipboard, and clear it after `clipboard-clear` seconds if it still holds this text.
     * @details The clearing survives the end of a one-shot pash: a detached helper does it.
     * @param text The value to copy. Clipboard history may retain a copy even after clearing.
     * @return Check ClipboardResult::autoClear before reporting a clearing deadline to the user.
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
 * @brief Where a program's output goes.
 */
enum class ProcessStream : std::uint8_t
{
    Null,    ///< Nowhere: the null device.
    Inherit, ///< pash's own stream, so the user sees it.
    Capture, ///< Into ProcessResult::output. Standard output only.
};

/**
 * @brief A program for Services::RunProcess().
 */
struct ProcessSpec
{
    /// The program and its arguments, passed as they are: never through a shell, so nothing in them is expanded. The
    /// program is an absolute path, or a bare name looked up in PATH, whose empty and relative entries (the current
    /// directory) are skipped. A relative path such as `bin/git` is refused. There is no working directory to give:
    /// the program runs in pash's, so pass the directory as an argument (`git -C DIR`).
    std::vector<std::string> argv;

    /// Variables added to, or replacing those of, pash's environment.
    std::vector<std::pair<std::string, std::string>> environment;

    /// Variables of pash's environment the program does not get. Applied before `environment`.
    std::vector<std::string> unsetEnvironment;

    ProcessStream stdoutMode = ProcessStream::Null;
    ProcessStream stderrMode = ProcessStream::Inherit; ///< Null or Inherit.

    /// Captured output beyond this is dropped, and ProcessResult::outputTruncated says so.
    std::size_t maxOutput = std::size_t{ 1 } << 20;
};

/**
 * @brief How a program ended.
 */
struct ProcessResult
{
    int exitCode = -1;            ///< Its exit status; 128 + the signal number if a signal ended it (POSIX).
    bool interrupted = false;     ///< Whether the user pressed Ctrl-C (or Ctrl-\) while it ran.
    bool outputTruncated = false; ///< Whether captured output went past ProcessSpec::maxOutput.
    std::string output;           ///< Its standard output, with ProcessStream::Capture. Not wiped: nothing secret.
};

/**
 * @brief A profile being put together in a directory of its own, such as by `git clone`, which becomes a profile only
 * when it is published (Services::DraftProfile()).
 * @details Until then nothing lists, picks or opens it. A draft destroyed unpublished is removed, with everything in
 * it, so a failure leaves nothing behind.
 */
class PASH_SDK_API ProfileDraft
{
public:
    virtual ~ProfileDraft();

    /// The name it will have.
    virtual const std::string& Name() const = 0;

    /// Where to put it together: empty at first, and private to the user.
    virtual const std::filesystem::path& Directory() const = 0;

    /**
     * @brief Make it the profile Name(), if it holds one: a vault pash can read, without the files that belong to the
     * device a vault is on (`pash.lock`, `pash.db.bak`).
     * @details The name is checked again, since another profile may have taken it meanwhile. Afterwards the draft is
     * done: destroying it changes nothing.
     * @throws core::Error If it is not a profile, or the name is taken; the draft is still there to remove.
     */
    virtual ProfileInfo Publish() = 0;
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
 * @ingroup sdk_api
 */
class PASH_SDK_API Services
{
public:
    virtual ~Services();

    /// @brief Borrow the host clipboard. Copy and clear can fail even when a service is present.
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
     * @brief Start a new profile (ProfileDraft). Needs no profile access: the profile does not exist yet.
     * @throws core::InvalidName If the name is not a profile name; core::AlreadyExists If a profile has it, also when
     * only its case differs; core::IoError
     */
    virtual std::unique_ptr<ProfileDraft> DraftProfile(std::string_view name) = 0;

    /**
     * @brief This device's name: its host name up to the first dot, as the prompt's `\h` shows it. Empty if the
     * system does not say.
     */
    virtual std::string DeviceName() = 0;

    /**
     * @brief Look a program up the way RunProcess() does, so a command can say what to install or configure.
     * @return Its path, or nothing if there is none, or it is a relative path such as `bin/git`.
     */
    virtual std::optional<std::filesystem::path> FindProgram(std::string_view name) = 0;

    /**
     * @brief Run a program in the foreground and wait for it (ProcessSpec).
     * @details Standard input is the null device: a program that asks something, such as git for a password, opens
     * the terminal itself. Ctrl-C reaches the program, which usually stops, but not pash: ProcessResult::interrupted
     * says that it came, and the command should then return ExitCode::Interrupted. pash's own output is flushed
     * first, so it comes before the program's.
     * @throws sdk::Error If the program cannot be found or started.
     */
    virtual ProcessResult RunProcess(const ProcessSpec& spec) = 0;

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
