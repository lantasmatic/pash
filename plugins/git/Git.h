/**
 * @file Git.h
 * @brief Runs git for the plugin, always with the same protections (ARCHITECTURE.md §12.2).
 */

#pragma once

#include <pash/sdk/sdk.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pash::plugins::git
{

/// The pash.conf setting that names the git program.
inline constexpr std::string_view kProgramSetting = "git.program";

/**
 * @brief How a call finds its repository.
 */
enum class Scope : std::uint8_t
{
    /// The profile's own repository: GIT_DIR and GIT_WORK_TREE name it, so git never finds another one, such as a
    /// dotfiles repository that holds PASH_HOME.
    Repository,
    /// Only `-C DIR`, for `init`, which creates the repository: with GIT_WORK_TREE set, git would record
    /// `core.worktree` in it.
    Directory,
};

/**
 * @brief One call of git.
 */
struct Call
{
    std::vector<std::string> args; ///< After the options every call gets: the subcommand and its arguments.
    sdk::ProcessStream out = sdk::ProcessStream::Capture;
    sdk::ProcessStream err = sdk::ProcessStream::Inherit;
    bool readOnly = false; ///< Changes nothing (`--no-optional-locks`): `status` and `log` run under a shared lock.
    bool commits = false;  ///< Makes a commit: pash's own identity fills in a name or email git has none for.
    std::size_t maxOutput = std::size_t{ 1 } << 20;
};

/**
 * @brief git in one profile directory.
 * @details Every call gets `--no-pager`, hooks switched off, no fsmonitor, symlinks and line endings left alone, the
 * `ext::` transport refused, no submodules and no git work left running in the background. Standard input is the null
 * device; git asks for credentials on the terminal itself, and is told not to ask when there is none.
 */
class Git
{
public:
    /**
     * @throws sdk::Error If the program (`git.program`, by default `git` in PATH) cannot be found.
     */
    Git(sdk::Context& ctx, std::filesystem::path directory, Scope scope = Scope::Repository);

    const std::filesystem::path& Directory() const noexcept
    {
        return _directory;
    }

    /**
     * @brief Run a call; how git ended is returned, not thrown.
     * @throws sdk::Error With ExitCode::Interrupted after Ctrl-C.
     */
    sdk::ProcessResult Try(const Call& call);

    /**
     * @brief Run a call that must succeed.
     * @return What it printed, with Call::out set to Capture.
     * @throws sdk::Error If git fails ("git push failed"; git said why on stderr), or prints more than
     * Call::maxOutput.
     */
    std::string Run(const Call& call);

    /**
     * @brief A read-only query that must succeed: its output, without the final line break.
     */
    std::string Query(std::vector<std::string> args);

    /**
     * @brief A read-only query whose exit code is the answer, such as `rev-parse --verify -q REF`. Prints nothing.
     */
    bool Holds(std::vector<std::string> args);

    /**
     * @brief Whether to pass `-q` to commands that talk to a remote: their progress is only for a terminal.
     */
    bool Quiet() const noexcept;

private:
    std::vector<std::string> Arguments(const Call& call);
    std::vector<std::string> Identity();

    sdk::Context& _ctx;
    std::filesystem::path _directory;
    Scope _scope;
    std::string _program;
    std::optional<std::vector<std::string>> _identity;
};

/**
 * @brief A path as UTF-8, the way git takes it on every platform.
 */
std::string PathText(const std::filesystem::path& path);

/**
 * @brief Check a value for `git.program`: a name looked up in PATH, or an absolute path.
 * @return Empty if it is fine, otherwise why not (sdk::SettingCheck).
 */
std::string CheckProgram(std::string_view value);

} // namespace pash::plugins::git
