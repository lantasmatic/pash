#include "pash/console/Key.h"

#include "pash/console/Text.h"

#include <string>

namespace pash::console
{

namespace
{

const char* KeyName(Key key) noexcept
{
    switch (key)
    {
    case Key::Char:
        return "Char";
    case Key::Enter:
        return "Enter";
    case Key::Tab:
        return "Tab";
    case Key::Backspace:
        return "Backspace";
    case Key::Delete:
        return "Delete";
    case Key::Escape:
        return "Escape";
    case Key::Up:
        return "Up";
    case Key::Down:
        return "Down";
    case Key::Left:
        return "Left";
    case Key::Right:
        return "Right";
    case Key::Home:
        return "Home";
    case Key::End:
        return "End";
    case Key::PageUp:
        return "PageUp";
    case Key::PageDown:
        return "PageDown";
    case Key::Insert:
        return "Insert";
    case Key::F1:
        return "F1";
    case Key::F2:
        return "F2";
    case Key::F3:
        return "F3";
    case Key::F4:
        return "F4";
    case Key::F5:
        return "F5";
    case Key::F6:
        return "F6";
    case Key::F7:
        return "F7";
    case Key::F8:
        return "F8";
    case Key::F9:
        return "F9";
    case Key::F10:
        return "F10";
    case Key::F11:
        return "F11";
    case Key::F12:
        return "F12";
    case Key::Paste:
        return "Paste";
    case Key::Resize:
        return "Resize";
    case Key::Resume:
        return "Resume";
    case Key::Closed:
        return "Closed";
    }
    return "?";
}

} // namespace

std::string ToString(const KeyEvent& event)
{
    std::string name;
    if (event.modifiers & Modifier::Ctrl)
    {
        name += "Ctrl+";
    }
    if (event.modifiers & Modifier::Alt)
    {
        name += "Alt+";
    }
    if (event.modifiers & Modifier::Shift)
    {
        name += "Shift+";
    }

    if (event.key == Key::Char)
    {
        if (event.codepoint == ' ')
        {
            name += "Space";
        }
        else
        {
            std::string character;
            AppendUtf8(character, event.codepoint);
            name += EscapeControls(character);
        }
    }
    else if (event.key == Key::Paste)
    {
        name += "Paste(" + std::to_string(event.text.size()) + " bytes)";
    }
    else
    {
        name += KeyName(event.key);
    }
    return name;
}

} // namespace pash::console
