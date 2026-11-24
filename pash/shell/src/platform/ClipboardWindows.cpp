// The native Windows clipboard. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "platform/Clipboard.h"
#include "platform/WindowsText.h"

#include <pash/algo/Wipe.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>

#include <cstring>
#include <cwchar>
#include <exception>
#include <string>
#include <system_error>

namespace pash::shell::platform
{

namespace
{

/**
 * @brief Holds the clipboard open; another program may have it for a moment, so opening is retried briefly.
 */
class OpenClipboardScope
{
public:
    OpenClipboardScope()
    {
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            if (OpenClipboard(nullptr))
            {
                _open = true;
                return;
            }
            Sleep(25);
        }
        throw core::IoError("cannot open the clipboard",
                            std::error_code(static_cast<int>(GetLastError()), std::system_category()));
    }

    OpenClipboardScope(const OpenClipboardScope&) = delete;
    OpenClipboardScope& operator=(const OpenClipboardScope&) = delete;

    ~OpenClipboardScope()
    {
        if (_open)
        {
            CloseClipboard();
        }
    }

private:
    bool _open = false;
};

/**
 * @brief Put a DWORD in a registered clipboard format, such as "CanIncludeInClipboardHistory" = 0.
 */
void SetDwordFormat(const wchar_t* format, DWORD value)
{
    const UINT id = RegisterClipboardFormatW(format);
    if (id == 0)
    {
        return;
    }
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (!memory)
    {
        return;
    }
    if (void* data = GlobalLock(memory))
    {
        std::memcpy(data, &value, sizeof(value));
        GlobalUnlock(memory);
        if (SetClipboardData(id, memory))
        {
            return; // the clipboard owns it now
        }
    }
    GlobalFree(memory);
}

class WindowsClipboard final : public ClipboardBackend
{
public:
    std::string_view Name() const noexcept override
    {
        return "windows";
    }

    void Write(std::string_view text) override
    {
        std::wstring wide = detail::Widen(text);
        const std::size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!memory)
        {
            algo::SecureWipe(wide.data(), wide.size() * sizeof(wchar_t));
            throw core::IoError("cannot allocate clipboard memory");
        }
        if (void* data = GlobalLock(memory))
        {
            std::memcpy(data, wide.c_str(), bytes);
            GlobalUnlock(memory);
        }
        algo::SecureWipe(wide.data(), wide.size() * sizeof(wchar_t));

        const OpenClipboardScope open;
        EmptyClipboard();
        if (!SetClipboardData(CF_UNICODETEXT, memory))
        {
            const DWORD error = GetLastError();
            GlobalFree(memory);
            throw core::IoError("cannot set the clipboard",
                                std::error_code(static_cast<int>(error), std::system_category()));
        }
        // Keep the secret out of clipboard managers, the clipboard history (Win+V) and cloud clipboard sync.
        SetDwordFormat(L"ExcludeClipboardContentFromMonitorProcessing", 0);
        SetDwordFormat(L"CanIncludeInClipboardHistory", 0);
        SetDwordFormat(L"CanUploadToCloudClipboard", 0);
    }

    bool CanRead() const noexcept override
    {
        return true;
    }

    bool Read(console::SecretSink& out) override
    {
        try
        {
            const OpenClipboardScope open;
            HANDLE memory = GetClipboardData(CF_UNICODETEXT);
            if (!memory)
            {
                return false;
            }
            const auto* data = static_cast<const wchar_t*>(GlobalLock(memory));
            if (!data)
            {
                return false;
            }
            std::string narrow = detail::Narrow(std::wstring_view(data, wcsnlen(data, GlobalSize(memory) / 2)));
            GlobalUnlock(memory);
            out.Append(narrow);
            algo::SecureWipe(narrow.data(), narrow.size());
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    void Clear() override
    {
        const OpenClipboardScope open;
        EmptyClipboard();
    }
};

} // namespace

std::unique_ptr<ClipboardBackend> MakeWindowsClipboard()
{
    return std::make_unique<WindowsClipboard>();
}

} // namespace pash::shell::platform

#endif // defined(PASH_PLATFORM_WINDOWS)
