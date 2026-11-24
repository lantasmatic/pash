/**
 * @file KeyDecoder.h
 * @brief Turns the bytes a terminal sends into key events.
 */

#pragma once

#include "pash/console/Export.h"
#include "pash/console/Key.h"

#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace pash::console
{

/**
 * @brief Settings of a KeyDecoder.
 */
struct KeyDecoderOptions
{
    /// The terminal's erase character (termios VERASE): 0x7F or 0x08. It decodes as Backspace; the other one of the
    /// two as Backspace (0x7F) or Ctrl+Backspace (0x08).
    char erase = '\x7F';

    /// Pasted text beyond this many bytes is dropped.
    std::size_t maxPaste = std::size_t{ 1 } << 20;
};

/**
 * @brief Incremental decoder of the input of xterm-compatible terminals (and of Windows consoles with virtual
 * terminal input).
 * @details
 * - UTF-8 is assembled across Feed() calls. Invalid bytes become U+FFFD and decoding resumes at the next byte.
 * - Control characters become Ctrl+letter, Enter, Tab or Backspace. ESC before a key means Alt.
 * - CSI and SS3 sequences become keys with modifiers: arrows, Home, End, Insert, Delete, PageUp, PageDown, F1-F12
 *   and Shift+Tab, in the xterm, VT220, rxvt and Linux console variants, plus CSI u and modifyOtherKeys.
 * - Bracketed paste becomes one Key::Paste event.
 * - Sequences it does not know are dropped rather than typed.
 *
 * A lone ESC is ambiguous: the reader calls Flush() when no further byte arrives within its escape timeout.
 * Consumed bytes are wiped, because the input may be a password.
 */
class PASH_CONSOLE_API KeyDecoder
{
public:
    explicit KeyDecoder(KeyDecoderOptions options = {});

    KeyDecoder(const KeyDecoder&) = delete;
    KeyDecoder& operator=(const KeyDecoder&) = delete;

    /// Wipes the buffered input.
    ~KeyDecoder();

    /**
     * @brief Set the erase character (termios VERASE), read when the terminal enters raw mode.
     */
    void SetErase(char erase) noexcept;

    /**
     * @brief Decode more input. Complete events are queued for Next().
     */
    void Feed(std::string_view bytes);

    /**
     * @brief The next decoded event, if any.
     */
    std::optional<KeyEvent> Next();

    /**
     * @brief Whether bytes are waiting for the rest of a sequence (a lone ESC, part of a UTF-8 character or of an
     * escape sequence).
     */
    bool Pending() const noexcept;

    /**
     * @brief Whether a bracketed paste is being received.
     */
    bool InPaste() const noexcept;

    /**
     * @brief No more input arrived in time: finish what is pending.
     * @details A lone ESC becomes Escape, `ESC [` and `ESC O` become Alt+[ and Alt+O, a truncated UTF-8 character
     * becomes U+FFFD, a longer incomplete sequence is dropped, and an unterminated paste is delivered as it is.
     */
    void Flush();

    /**
     * @brief Drop and wipe everything buffered, including queued events.
     */
    void Reset() noexcept;

private:
    enum class Step
    {
        Done,       // consumed some bytes
        Incomplete, // needs more bytes
    };

    Step DecodeOne();
    Step DecodeEscape();
    Step DecodeCsi(std::size_t start, std::uint8_t extraModifiers);
    Step DecodeSs3(std::size_t start, std::uint8_t extraModifiers);
    Step DecodeChar(std::size_t start, std::uint8_t extraModifiers);
    void ContinuePaste();
    void Consume(std::size_t count) noexcept;
    void Emit(KeyEvent event);

    KeyDecoderOptions _options;
    std::string _buffer;
    std::deque<KeyEvent> _events;
    bool _inPaste = false;
    std::string _paste;
    bool _pasteTruncated = false;
};

} // namespace pash::console
