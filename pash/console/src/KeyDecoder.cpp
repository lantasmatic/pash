#include "pash/console/KeyDecoder.h"

#include "pash/console/Text.h"

#include "Wipe.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace pash::console
{

namespace
{

constexpr char kEscape = '\x1B';
constexpr std::string_view kPasteEnd = "\x1B[201~";

// Room for one read plus whatever incomplete sequence is pending. Reserved once, so the buffer never reallocates
// and never leaves an unwiped copy of the input behind.
constexpr std::size_t kBufferCapacity = 4096;

// A CSI sequence longer than this is not a key: drop it.
constexpr std::size_t kMaxSequence = 64;

// Kitty's functional keys live in the private use area; they have no character to insert.
constexpr char32_t kPrivateUseFirst = 0xE000;
constexpr char32_t kPrivateUseLast = 0xF8FF;

std::uint8_t ModifiersFromParameter(int parameter) noexcept
{
    // xterm encodes modifiers as 1 + (Shift 1 | Alt 2 | Ctrl 4 | Meta 8).
    if (parameter <= 1)
    {
        return Modifier::None;
    }
    const int bits = parameter - 1;
    std::uint8_t modifiers = Modifier::None;
    if (bits & 1)
    {
        modifiers |= Modifier::Shift;
    }
    if (bits & (2 | 8))
    {
        modifiers |= Modifier::Alt;
    }
    if (bits & 4)
    {
        modifiers |= Modifier::Ctrl;
    }
    return modifiers;
}

std::size_t Utf8Length(unsigned char lead) noexcept
{
    if (lead < 0x80)
    {
        return 1;
    }
    if (lead >= 0xC2 && lead <= 0xDF)
    {
        return 2;
    }
    if (lead >= 0xE0 && lead <= 0xEF)
    {
        return 3;
    }
    if (lead >= 0xF0 && lead <= 0xF4)
    {
        return 4;
    }
    return 0;
}

std::vector<int> ParseParameters(std::string_view text)
{
    std::vector<int> parameters;
    std::size_t i = 0;
    while (i <= text.size())
    {
        const std::size_t end = std::min(text.find(';', i), text.size());
        int value = 0;
        // Sub-parameters (after ':') are ignored.
        for (std::size_t j = i; j < end && text[j] >= '0' && text[j] <= '9'; ++j)
        {
            value = std::min(value * 10 + (text[j] - '0'), 1'000'000);
        }
        parameters.push_back(value);
        i = end + 1;
    }
    return parameters;
}

std::optional<Key> TildeKey(int code) noexcept
{
    switch (code)
    {
    case 1:
    case 7:
        return Key::Home;
    case 2:
        return Key::Insert;
    case 3:
        return Key::Delete;
    case 4:
    case 8:
        return Key::End;
    case 5:
        return Key::PageUp;
    case 6:
        return Key::PageDown;
    case 11:
        return Key::F1;
    case 12:
        return Key::F2;
    case 13:
        return Key::F3;
    case 14:
        return Key::F4;
    case 15:
        return Key::F5;
    case 17:
        return Key::F6;
    case 18:
        return Key::F7;
    case 19:
        return Key::F8;
    case 20:
        return Key::F9;
    case 21:
        return Key::F10;
    case 23:
        return Key::F11;
    case 24:
        return Key::F12;
    default:
        return std::nullopt;
    }
}

std::optional<Key> ArrowKey(char final) noexcept
{
    switch (final)
    {
    case 'A':
        return Key::Up;
    case 'B':
        return Key::Down;
    case 'C':
        return Key::Right;
    case 'D':
        return Key::Left;
    default:
        return std::nullopt;
    }
}

// The application keypad: ESC O p … ESC O y are the digits, and a few operators.
std::optional<char32_t> KeypadSymbol(char final) noexcept
{
    if (final >= 'p' && final <= 'y')
    {
        return static_cast<char32_t>('0' + (final - 'p'));
    }
    switch (final)
    {
    case 'j':
        return U'*';
    case 'k':
        return U'+';
    case 'l':
        return U',';
    case 'm':
        return U'-';
    case 'n':
        return U'.';
    case 'o':
        return U'/';
    case 'X':
        return U'=';
    default:
        return std::nullopt;
    }
}

// A key reported by code point (CSI u, modifyOtherKeys).
std::optional<KeyEvent> CodepointKey(char32_t codepoint, std::uint8_t modifiers)
{
    switch (codepoint)
    {
    case 13:
        return KeyEvent::Of(Key::Enter, modifiers);
    case 9:
        return KeyEvent::Of(Key::Tab, modifiers);
    case 27:
        return KeyEvent::Of(Key::Escape, modifiers);
    case 8:
    case 127:
        return KeyEvent::Of(Key::Backspace, modifiers);
    default:
        break;
    }
    if (codepoint < 0x20 || codepoint > 0x10FFFF || (codepoint >= kPrivateUseFirst && codepoint <= kPrivateUseLast))
    {
        return std::nullopt;
    }
    if (modifiers & Modifier::Shift)
    {
        // The code point is the unshifted key: Shift+a is 'A'.
        if (codepoint >= 'a' && codepoint <= 'z')
        {
            codepoint -= 'a' - 'A';
        }
        modifiers &= static_cast<std::uint8_t>(~Modifier::Shift);
    }
    if ((modifiers & Modifier::Ctrl) && codepoint >= 'A' && codepoint <= 'Z')
    {
        codepoint += 'a' - 'A';
    }
    return KeyEvent::Char(codepoint, modifiers);
}

} // namespace

KeyDecoder::KeyDecoder(KeyDecoderOptions options) : _options(options)
{
    _buffer.reserve(kBufferCapacity);
}

KeyDecoder::~KeyDecoder()
{
    Reset();
}

void KeyDecoder::SetErase(char erase) noexcept
{
    _options.erase = erase == '\x08' ? '\x08' : '\x7F';
}

void KeyDecoder::Feed(std::string_view bytes)
{
    while (!bytes.empty())
    {
        if (_buffer.size() >= kBufferCapacity)
        {
            // Only reachable with a pathological pending sequence: give up on it.
            detail::WipeString(_buffer);
            _buffer.reserve(kBufferCapacity);
        }
        const std::size_t count = std::min(bytes.size(), kBufferCapacity - _buffer.size());
        _buffer.append(bytes.substr(0, count));
        bytes.remove_prefix(count);

        while (!_buffer.empty())
        {
            if (_inPaste)
            {
                ContinuePaste();
                if (_inPaste)
                {
                    break;
                }
                continue;
            }
            if (DecodeOne() == Step::Incomplete)
            {
                break;
            }
        }
    }
}

std::optional<KeyEvent> KeyDecoder::Next()
{
    if (_events.empty())
    {
        return std::nullopt;
    }
    KeyEvent event = std::move(_events.front());
    _events.pop_front();
    return event;
}

bool KeyDecoder::Pending() const noexcept
{
    return !_buffer.empty() || _inPaste;
}

bool KeyDecoder::InPaste() const noexcept
{
    return _inPaste;
}

void KeyDecoder::Flush()
{
    if (_inPaste)
    {
        // An unterminated paste: deliver what arrived, including a partial end marker.
        detail::AppendWiped(_paste, _buffer);
        Consume(_buffer.size());
        _inPaste = false;
        KeyEvent event = KeyEvent::Of(Key::Paste);
        event.text = std::move(_paste);
        _paste.clear();
        Emit(std::move(event));
    }

    while (!_buffer.empty())
    {
        if (_buffer[0] == kEscape)
        {
            if (_buffer.size() == 1)
            {
                Emit(KeyEvent::Of(Key::Escape));
                Consume(1);
            }
            else if (_buffer.size() == 2 && (_buffer[1] == '[' || _buffer[1] == 'O'))
            {
                Emit(KeyEvent::Char(static_cast<unsigned char>(_buffer[1]), Modifier::Alt));
                Consume(2);
            }
            else if (_buffer[1] == kEscape)
            {
                Emit(KeyEvent::Of(Key::Escape));
                Consume(1);
            }
            else
            {
                Consume(_buffer.size()); // an incomplete escape sequence
            }
        }
        else
        {
            Emit(KeyEvent::Char(kReplacementCharacter)); // a truncated UTF-8 character
            Consume(1);
        }
        // Whatever follows may decode now.
        while (!_buffer.empty() && !_inPaste && DecodeOne() == Step::Done)
        {
        }
    }
}

void KeyDecoder::Reset() noexcept
{
    detail::WipeString(_buffer);
    detail::WipeString(_paste);
    for (KeyEvent& event : _events)
    {
        detail::WipeString(event.text);
    }
    _events.clear();
    _inPaste = false;
    _pasteTruncated = false;
}

KeyDecoder::Step KeyDecoder::DecodeOne()
{
    if (_buffer[0] == kEscape)
    {
        return DecodeEscape();
    }
    return DecodeChar(0, Modifier::None);
}

KeyDecoder::Step KeyDecoder::DecodeEscape()
{
    if (_buffer.size() < 2)
    {
        return Step::Incomplete;
    }
    switch (_buffer[1])
    {
    case '[':
        return DecodeCsi(2, Modifier::None);
    case 'O':
        return DecodeSs3(2, Modifier::None);
    case kEscape:
        // ESC ESC [ … is Alt plus that key (macOS terminals send it for Option+arrow). Otherwise the first ESC is a
        // key of its own.
        if (_buffer.size() < 3)
        {
            return Step::Incomplete;
        }
        if (_buffer[2] == '[')
        {
            return DecodeCsi(3, Modifier::Alt);
        }
        if (_buffer[2] == 'O')
        {
            return DecodeSs3(3, Modifier::Alt);
        }
        Emit(KeyEvent::Of(Key::Escape));
        Consume(1);
        return Step::Done;
    default:
        return DecodeChar(1, Modifier::Alt);
    }
}

KeyDecoder::Step KeyDecoder::DecodeChar(std::size_t start, std::uint8_t extraModifiers)
{
    const auto byte = static_cast<unsigned char>(_buffer[start]);
    if (byte < 0x20 || byte == 0x7F)
    {
        KeyEvent event;
        switch (byte)
        {
        case 0x00:
            event = KeyEvent::Char(' ', Modifier::Ctrl);
            break;
        case '\t':
            event = KeyEvent::Of(Key::Tab);
            break;
        case '\r':
        case '\n':
            event = KeyEvent::Of(Key::Enter);
            break;
        case 0x1B:
            event = KeyEvent::Of(Key::Escape);
            break;
        case 0x1C:
            event = KeyEvent::Char('\\', Modifier::Ctrl);
            break;
        case 0x1D:
            event = KeyEvent::Char(']', Modifier::Ctrl);
            break;
        case 0x1E:
            event = KeyEvent::Char('^', Modifier::Ctrl);
            break;
        case 0x1F:
            event = KeyEvent::Char('_', Modifier::Ctrl);
            break;
        default:
            if (static_cast<char>(byte) == _options.erase || byte == 0x7F)
            {
                event = KeyEvent::Of(Key::Backspace);
            }
            else if (byte == 0x08)
            {
                event = KeyEvent::Of(Key::Backspace, Modifier::Ctrl);
            }
            else
            {
                event = KeyEvent::Char(static_cast<char32_t>('a' + byte - 1), Modifier::Ctrl);
            }
            break;
        }
        event.modifiers |= extraModifiers;
        Emit(std::move(event));
        Consume(start + 1);
        return Step::Done;
    }

    const std::size_t expected = Utf8Length(byte);
    const std::size_t available = _buffer.size() - start;
    if (expected > available)
    {
        // Wait for the rest, unless what arrived already shows the sequence is broken.
        bool broken = false;
        for (std::size_t i = 1; i < available; ++i)
        {
            if ((static_cast<unsigned char>(_buffer[start + i]) & 0xC0) != 0x80)
            {
                broken = true;
            }
        }
        if (!broken)
        {
            return Step::Incomplete;
        }
    }
    const Utf8Char decoded = DecodeUtf8(std::string_view(_buffer).substr(start));
    Emit(KeyEvent::Char(decoded.codepoint, extraModifiers));
    Consume(start + decoded.length);
    return Step::Done;
}

KeyDecoder::Step KeyDecoder::DecodeCsi(std::size_t start, std::uint8_t extraModifiers)
{
    const std::size_t size = _buffer.size();
    if (start >= size)
    {
        return Step::Incomplete;
    }

    // The Linux console's F1-F5: ESC [ [ A … ESC [ [ E.
    if (_buffer[start] == '[')
    {
        if (start + 1 >= size)
        {
            return Step::Incomplete;
        }
        const char final = _buffer[start + 1];
        if (final >= 'A' && final <= 'E')
        {
            Emit(KeyEvent::Of(static_cast<Key>(static_cast<int>(Key::F1) + (final - 'A')), extraModifiers));
        }
        Consume(start + 2);
        return Step::Done;
    }

    const bool privateMarker =
        _buffer[start] == '<' || _buffer[start] == '=' || _buffer[start] == '>' || _buffer[start] == '?';
    std::size_t i = start;
    while (i < size)
    {
        const auto byte = static_cast<unsigned char>(_buffer[i]);
        if (byte >= 0x40 && byte <= 0x7E)
        {
            break;
        }
        if (byte < 0x20 || byte > 0x3F || i - start > kMaxSequence)
        {
            Consume(i); // malformed or runaway: drop it, keep the stray byte
            return Step::Done;
        }
        ++i;
    }
    if (i >= size)
    {
        return Step::Incomplete;
    }

    const char final = _buffer[i];
    const std::vector<int> parameters = ParseParameters(std::string_view(_buffer).substr(start, i - start));
    Consume(i + 1);
    if (privateMarker)
    {
        return Step::Done; // mouse reports, device attributes: not keys
    }

    const int first = parameters.empty() ? 0 : parameters[0];
    const int second = parameters.size() > 1 ? parameters[1] : 0;
    std::uint8_t modifiers = extraModifiers | ModifiersFromParameter(second);

    if (const auto arrow = ArrowKey(final))
    {
        if (parameters.size() == 1)
        {
            modifiers |= ModifiersFromParameter(first); // CSI 5 C: an old form of Ctrl+Right
        }
        Emit(KeyEvent::Of(*arrow, modifiers));
        return Step::Done;
    }

    switch (final)
    {
    case 'H':
        Emit(KeyEvent::Of(Key::Home, modifiers));
        break;
    case 'F':
        Emit(KeyEvent::Of(Key::End, modifiers));
        break;
    case 'P':
    case 'Q':
    case 'R':
    case 'S':
        Emit(KeyEvent::Of(static_cast<Key>(static_cast<int>(Key::F1) + (final - 'P')), modifiers));
        break;
    case 'Z':
        Emit(KeyEvent::Of(Key::Tab, modifiers | Modifier::Shift));
        break;
    case 'a':
    case 'b':
    case 'c':
    case 'd': {
        // rxvt: Shift+arrow.
        static constexpr Key kRxvtArrows[] = { Key::Up, Key::Down, Key::Right, Key::Left };
        Emit(KeyEvent::Of(kRxvtArrows[final - 'a'], modifiers | Modifier::Shift));
        break;
    }
    case 'u':
        if (const auto event = CodepointKey(static_cast<char32_t>(first), modifiers))
        {
            Emit(*event);
        }
        break;
    case '~':
    case '^':
    case '$':
    case '@': {
        if (first == 200)
        {
            _inPaste = true;
            _pasteTruncated = false;
            detail::WipeString(_paste);
            break;
        }
        if (first == 27 && parameters.size() >= 3)
        {
            // xterm modifyOtherKeys: CSI 27 ; modifiers ; code point ~
            if (const auto event = CodepointKey(static_cast<char32_t>(parameters[2]), modifiers))
            {
                Emit(*event);
            }
            break;
        }
        // rxvt marks modifiers with the final byte.
        if (final == '^')
        {
            modifiers |= Modifier::Ctrl;
        }
        else if (final == '$')
        {
            modifiers |= Modifier::Shift;
        }
        else if (final == '@')
        {
            modifiers |= Modifier::Ctrl | Modifier::Shift;
        }
        if (const auto key = TildeKey(first))
        {
            Emit(KeyEvent::Of(*key, modifiers));
        }
        break;
    }
    default:
        break; // unknown: dropped
    }
    return Step::Done;
}

KeyDecoder::Step KeyDecoder::DecodeSs3(std::size_t start, std::uint8_t extraModifiers)
{
    const std::size_t size = _buffer.size();
    if (start >= size)
    {
        return Step::Incomplete;
    }
    std::uint8_t modifiers = extraModifiers;
    std::size_t position = start;
    if (_buffer[position] >= '1' && _buffer[position] <= '9')
    {
        // An old form with modifiers: ESC O 5 C.
        if (position + 1 >= size)
        {
            return Step::Incomplete;
        }
        modifiers |= ModifiersFromParameter(_buffer[position] - '0');
        ++position;
    }
    const char final = _buffer[position];
    Consume(position + 1);

    if (const auto arrow = ArrowKey(final))
    {
        Emit(KeyEvent::Of(*arrow, modifiers));
        return Step::Done;
    }
    switch (final)
    {
    case 'H':
        Emit(KeyEvent::Of(Key::Home, modifiers));
        break;
    case 'F':
        Emit(KeyEvent::Of(Key::End, modifiers));
        break;
    case 'P':
    case 'Q':
    case 'R':
    case 'S':
        Emit(KeyEvent::Of(static_cast<Key>(static_cast<int>(Key::F1) + (final - 'P')), modifiers));
        break;
    case 'M':
        Emit(KeyEvent::Of(Key::Enter, modifiers)); // keypad Enter
        break;
    case 'a':
    case 'b':
    case 'c':
    case 'd': {
        // rxvt: Ctrl+arrow.
        static constexpr Key kRxvtArrows[] = { Key::Up, Key::Down, Key::Right, Key::Left };
        Emit(KeyEvent::Of(kRxvtArrows[final - 'a'], modifiers | Modifier::Ctrl));
        break;
    }
    default:
        if (const auto symbol = KeypadSymbol(final))
        {
            Emit(KeyEvent::Char(*symbol, modifiers));
        }
        break;
    }
    return Step::Done;
}

void KeyDecoder::ContinuePaste()
{
    std::size_t take = 0;
    std::size_t consume = 0;
    bool finished = false;
    const std::size_t end = _buffer.find(kPasteEnd);
    if (end != std::string::npos)
    {
        take = end;
        consume = end + kPasteEnd.size();
        finished = true;
    }
    else
    {
        // Keep a tail that may be the beginning of the end marker.
        std::size_t keep = std::min(_buffer.size(), kPasteEnd.size() - 1);
        while (keep > 0 && std::string_view(_buffer).substr(_buffer.size() - keep) != kPasteEnd.substr(0, keep))
        {
            --keep;
        }
        take = _buffer.size() - keep;
        consume = take;
    }

    std::string_view chunk = std::string_view(_buffer).substr(0, take);
    if (!_pasteTruncated && _paste.size() + chunk.size() > _options.maxPaste)
    {
        // Cut at a character boundary and drop the rest of the paste.
        std::size_t room = _options.maxPaste - std::min(_paste.size(), _options.maxPaste);
        while (room > 0 && room < chunk.size() && (static_cast<unsigned char>(chunk[room]) & 0xC0) == 0x80)
        {
            --room;
        }
        chunk = chunk.substr(0, room);
        detail::AppendWiped(_paste, chunk);
        _pasteTruncated = true;
    }
    else if (!_pasteTruncated)
    {
        detail::AppendWiped(_paste, chunk);
    }
    Consume(consume);

    if (!finished)
    {
        return;
    }

    // Normalise line breaks: terminals send CR for Enter, so pasted lines arrive as CR or CR LF.
    std::string text;
    text.reserve(_paste.size());
    for (std::size_t i = 0; i < _paste.size(); ++i)
    {
        if (_paste[i] == '\r')
        {
            text += '\n';
            if (i + 1 < _paste.size() && _paste[i + 1] == '\n')
            {
                ++i;
            }
        }
        else
        {
            text += _paste[i];
        }
    }
    detail::WipeString(_paste);
    _inPaste = false;
    KeyEvent event = KeyEvent::Of(Key::Paste);
    event.text = std::move(text);
    Emit(std::move(event));
}

void KeyDecoder::Consume(std::size_t count) noexcept
{
    count = std::min(count, _buffer.size());
    const std::size_t remaining = _buffer.size() - count;
    if (remaining > 0)
    {
        std::memmove(_buffer.data(), _buffer.data() + count, remaining);
    }
    detail::Wipe(_buffer.data() + remaining, count);
    _buffer.resize(remaining);
}

void KeyDecoder::Emit(KeyEvent event)
{
    _events.push_back(std::move(event));
}

} // namespace pash::console
