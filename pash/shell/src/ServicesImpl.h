/**
 * @file ServicesImpl.h
 * @brief The shell's sdk::Services: the clipboard, standard input and nested shells.
 */

#pragma once

#include <pash/sdk/Services.h>

#include <functional>

namespace pash::shell
{

/**
 * @brief Shell-wide services. Commands reach them through their Context, which adds the per-dispatch checks
 * (ContextImpl).
 */
class ServicesImpl final : public sdk::Services
{
public:
    using NestedRunner = std::function<sdk::ExitCode(const sdk::NestedShellSpec&)>;

    /// Reads one line into the sink, starting it afresh; false at the end of the input (platform::ReadLineFromFd()).
    using InputReader = std::function<bool(console::SecretSink&)>;

    ServicesImpl() = default;
    ~ServicesImpl() override;

    ServicesImpl(const ServicesImpl&) = delete;
    ServicesImpl& operator=(const ServicesImpl&) = delete;

    /**
     * @brief The clipboard, or null for none. Not owned.
     */
    void SetClipboard(sdk::Clipboard* clipboard) noexcept;

    /**
     * @brief What runs nested shells (the REPL), or empty for none.
     */
    void SetNestedRunner(NestedRunner runner);

    /**
     * @brief Where ReadInputLine() and ReadInput() read from, or empty for no input at all.
     */
    void SetInputReader(InputReader reader);

    /**
     * @throws sdk::Error If there is no clipboard.
     */
    sdk::Clipboard& GetClipboard() override;

    /**
     * @throws sdk::Error If nested shells are not available.
     */
    sdk::ExitCode RunNested(const sdk::NestedShellSpec& spec) override;

    bool ReadInputLine(console::SecretSink& out) override;

    void ReadInput(console::SecretSink& out, std::size_t limit) override;

private:
    sdk::Clipboard* _clipboard = nullptr;
    NestedRunner _nested;
    InputReader _input;
};

} // namespace pash::shell
