/**
 * @file Secret.h
 * @brief Where hidden input goes, and how secrets are shown.
 */

#pragma once

#include "pash/console/Export.h"

#include <chrono>
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace pash::console
{

class Console;

/**
 * @brief A caller-owned buffer that receives a secret, such as a password typed at a hidden prompt.
 * @details The console never keeps a secret itself: it appends what the user types straight into the sink, so the
 * caller decides where the secret lives (for pash, an algo::SecureString: locked memory, wiped on release). An
 * implementation must wipe whatever it removes or reallocates.
 * @ingroup console_api
 */
class PASH_CONSOLE_API SecretSink
{
public:
    virtual ~SecretSink();

    /**
     * @brief Append text. May throw (std::bad_alloc); the sink must then be unchanged.
     */
    virtual void Append(std::string_view text) = 0;

    /**
     * @brief Shorten to a number of bytes, wiping the removed tail.
     */
    virtual void Truncate(std::size_t size) noexcept = 0;

    /**
     * @brief Wipe everything.
     */
    virtual void Clear() noexcept = 0;

    /**
     * @brief The text so far. Prompts use it to delete whole characters and to compare confirmations.
     */
    virtual std::string_view View() const noexcept = 0;

    std::size_t Size() const noexcept
    {
        return View().size();
    }

    bool Empty() const noexcept
    {
        return View().empty();
    }
};

/**
 * @brief What SecretSinkFor needs from a type: algo::SecureString has exactly these members.
 */
template <class T>
concept SecretBuffer = requires(T& buffer, const T& constBuffer, std::string_view text, std::size_t size) {
    buffer.Append(text);
    buffer.Truncate(size);
    buffer.Clear();
    { constBuffer.View() } -> std::convertible_to<std::string_view>;
};

/**
 * @brief Adapts any SecretBuffer to a SecretSink, so the console can fill an algo::SecureString without depending
 * on algo:
 * @code
 * algo::SecureString password;
 * console::SecretSinkFor sink(password);
 * console::ReadSecret(console, "Master password: ", sink);
 * @endcode
 */
template <SecretBuffer T>
class SecretSinkFor final : public SecretSink
{
public:
    explicit SecretSinkFor(T& buffer) noexcept : _buffer(buffer)
    {
    }

    void Append(std::string_view text) override
    {
        _buffer.Append(text);
    }

    void Truncate(std::size_t size) noexcept override
    {
        _buffer.Truncate(size);
    }

    void Clear() noexcept override
    {
        _buffer.Clear();
    }

    std::string_view View() const noexcept override
    {
        return std::as_const(_buffer).View();
    }

private:
    T& _buffer;
};

/**
 * @brief What to show instead of a sensitive value: always "******", so the length is not revealed. An empty value
 * stays empty.
 */
PASH_CONSOLE_API std::string_view Mask(std::string_view value) noexcept;

/**
 * @brief Compare two secrets in time that depends only on their lengths.
 */
PASH_CONSOLE_API bool SecretsEqual(std::string_view lhs, std::string_view rhs) noexcept;

/**
 * @brief Settings of Reveal().
 */
struct RevealOptions
{
    /// How long the secret stays on screen if no key is pressed.
    std::chrono::milliseconds timeout{ 30'000 };

    /// The line shown below the secret.
    std::string_view hint = "Press any key to hide.";
};

/**
 * @brief Show a secret on the terminal until a key is pressed or the timeout passes, then erase it.
 * @details The secret is shown in the terminal's alternate screen, the one full-screen programs use, so it never
 * reaches the scrollback, and leaving that screen restores what was there before. Control characters in the
 * secret are escaped. The console's own copies of the screen contents are wiped.
 * @throws NoTerminalError If there is no controlling terminal.
 */
PASH_CONSOLE_API void Reveal(Console& console, std::string_view label, std::string_view secret,
                             const RevealOptions& options = {});

} // namespace pash::console
