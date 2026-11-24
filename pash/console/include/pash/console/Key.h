/**
 * @file Key.h
 * @brief Key events read from a terminal.
 */

#pragma once

#include "pash/console/Export.h"

#include <cstdint>
#include <string>

namespace pash::console
{

/**
 * @brief What a key event is.
 */
enum class Key : std::uint8_t
{
    Char, ///< A character, in KeyEvent::codepoint. Ctrl+A is Char 'a' with Modifier::Ctrl.
    Enter,
    Tab,
    Backspace,
    Delete,
    Escape,
    Up,
    Down,
    Left,
    Right,
    Home,
    End,
    PageUp,
    PageDown,
    Insert,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Paste,  ///< Bracketed paste: the pasted text is in KeyEvent::text, line breaks normalised to "\n".
    Resize, ///< The terminal window changed size.
    Resume, ///< The process was continued after a stop (SIGCONT): redraw.
    Closed, ///< The terminal's input ended (hangup).
};

/**
 * @brief Modifier bits of KeyEvent::modifiers.
 */
namespace Modifier
{
enum : std::uint8_t
{
    None = 0,
    Shift = 1u << 0, ///< Only for non-character keys: Shift+A is just 'A'.
    Alt = 1u << 1,   ///< Also Meta, and Esc pressed before the key.
    Ctrl = 1u << 2,
};
} // namespace Modifier

/**
 * @brief One key press, or a terminal event such as a resize.
 */
struct KeyEvent
{
    Key key = Key::Char;
    std::uint8_t modifiers = Modifier::None;
    char32_t codepoint = 0; ///< Key::Char only. Lower case for Ctrl+letter.
    std::string text;       ///< Key::Paste only. May hold a secret: wipe it when done.

    static KeyEvent Of(Key key, std::uint8_t modifiers = Modifier::None)
    {
        KeyEvent event;
        event.key = key;
        event.modifiers = modifiers;
        return event;
    }

    static KeyEvent Char(char32_t codepoint, std::uint8_t modifiers = Modifier::None)
    {
        KeyEvent event;
        event.codepoint = codepoint;
        event.modifiers = modifiers;
        return event;
    }

    /// Ctrl plus a letter or symbol, as typed: IsCtrl('a').
    bool IsCtrl(char c) const noexcept
    {
        return key == Key::Char && modifiers == Modifier::Ctrl && codepoint == static_cast<char32_t>(c);
    }

    /// Alt plus a character: IsAlt('b').
    bool IsAlt(char c) const noexcept
    {
        return key == Key::Char && modifiers == Modifier::Alt && codepoint == static_cast<char32_t>(c);
    }

    /// The key with exactly these modifiers.
    bool Is(Key k, std::uint8_t m = Modifier::None) const noexcept
    {
        return key == k && modifiers == m;
    }

    friend bool operator==(const KeyEvent&, const KeyEvent&) = default;
};

/**
 * @brief A readable name: "a", "Ctrl+Left", "Alt+Enter", "Paste(12 bytes)".
 */
PASH_CONSOLE_API std::string ToString(const KeyEvent& event);

} // namespace pash::console
