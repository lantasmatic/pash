/**
 * @file Repl.h
 * @brief The interactive shell and the nested shells of `edit` (ARCHITECTURE.md §4.7, §5.7).
 */

#pragma once

#include "Completer.h"
#include "DispatchMode.h"

#include <pash/console/LineEditor.h>
#include <pash/core/VaultPath.h>
#include <pash/sdk/ExitCode.h>
#include <pash/sdk/Services.h>

#include <optional>
#include <string>
#include <vector>

namespace pash::shell
{

class Shell;

/**
 * @brief Reads lines with the console's line editor and runs them through the dispatcher.
 * @details
 * - The prompt is `<profile>:<group>$ `, colored when the terminal allows it.
 * - Ctrl-C clears the line, Ctrl-D on an empty line leaves the shell (or the nested shell), and the history lives in
 *   memory only.
 * - `$N` refers to the results of the last `ls` or `find`, by path, and `$NAME` to a variable set with `set`.
 * - After `auto-lock` minutes without a key, the vault is locked; the line typed so far is kept.
 * - A nested shell (sdk::Services::RunNested) is one more frame on the same editor: same history, its own prompt,
 *   scope and command filter. `exit` leaves the innermost frame.
 */
class Repl
{
public:
    explicit Repl(Shell& shell);
    ~Repl();

    Repl(const Repl&) = delete;
    Repl& operator=(const Repl&) = delete;

    /**
     * @brief The interactive shell: print the banner, choose the profile and run lines until `exit` or Ctrl-D.
     * @details The banner is left out with --quiet or `banner = false` in .pash.conf. The vault is unlocked by the
     * first command that needs it, or at once with `unlock-at-start = true` in .pash.conf; then a wrong password or
     * Ctrl-C at the prompt ends the shell.
     * @return pash's exit status.
     */
    int Run();

    /**
     * @brief A nested shell scoped to one entry, until `exit` or Ctrl-D.
     * @return The status of its last command.
     * @throws sdk::Error If there is no terminal.
     */
    sdk::ExitCode RunNested(const sdk::NestedShellSpec& spec);

private:
    struct Frame
    {
        std::optional<std::string> prompt; ///< A nested shell's own prompt; none for the top level.
        DispatchMode mode;
    };

    /**
     * @brief The banner (banner::Preamble()), on the terminal: never into a redirected stdout.
     */
    void PrintBanner();

    /**
     * @brief Choose the profile at start-up: the usual rules, or a question when there are several. With none, offer
     * to create one.
     * @return An exit status if the shell cannot start.
     */
    std::optional<int> ChooseProfile();

    /**
     * @brief With no profile yet: ask whether to create one and its name, run `profile create` for it, and use it.
     * @return The status of a `profile create` that failed. None when the profile was created, and when the user
     * would rather not (then there is still no current profile).
     * @throws console::InterruptedError On Ctrl-C.
     */
    std::optional<int> OfferProfile();

    /**
     * @brief Run lines in a frame until it is left.
     * @return The status of the last command, or the code given to `exit`.
     */
    int Loop(const Frame& frame);

    std::string Prompt(const Frame& frame) const;

    Shell& _shell;
    console::LineEditor _editor;
    Completer _completer;
    std::vector<Frame> _frames;
};

} // namespace pash::shell
