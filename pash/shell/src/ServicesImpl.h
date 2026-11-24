/**
 * @file ServicesImpl.h
 * @brief The shell's sdk::Services: the clipboard and nested shells.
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
     * @throws sdk::Error If there is no clipboard.
     */
    sdk::Clipboard& GetClipboard() override;

    /**
     * @throws sdk::Error If nested shells are not available.
     */
    sdk::ExitCode RunNested(const sdk::NestedShellSpec& spec) override;

private:
    sdk::Clipboard* _clipboard = nullptr;
    NestedRunner _nested;
};

} // namespace pash::shell
