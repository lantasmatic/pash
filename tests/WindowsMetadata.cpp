// Inspect PE resources without loading a plugin or running the updater.
#include <windows.h>

#include <shellapi.h>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 10)
    {
        return 1;
    }
    const auto* path = argv[1];
    const std::wstring target = argv[2];
    const std::wstring config = argv[3];
    const std::wstring product = argv[4];
    const std::wstring version = argv[5];
    const std::wstring company = argv[6];
    const std::wstring author = argv[7];
    const std::wstring copyright = argv[8];
    const std::wstring homepage = argv[9];
    const bool debug = config == L"Debug";
    const bool executable = std::filesystem::path(path).extension() == L".exe";

    DWORD unused = 0;
    const DWORD size = GetFileVersionInfoSizeW(path, &unused);
    std::vector<BYTE> data(size);
    if (!size || !GetFileVersionInfoW(path, 0, size, data.data()))
    {
        return 1;
    }

    void* value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\", &value, &length) || length < sizeof(VS_FIXEDFILEINFO))
    {
        return 1;
    }
    const auto& info = *static_cast<VS_FIXEDFILEINFO*>(value);
    if (info.dwFileType != (executable ? VFT_APP : VFT_DLL) || ((info.dwFileFlags & VS_FF_DEBUG) != 0) != debug)
    {
        return 1;
    }

    if (executable)
    {
        HICON icon = nullptr;
        if (ExtractIconExW(path, 0, &icon, nullptr, 1) != 1 || !icon)
        {
            return 1;
        }
        DestroyIcon(icon);
    }

    auto field = [&](const std::wstring& key) -> std::wstring {
        const auto query = L"\\StringFileInfo\\040904B0\\" + key;
        if (!VerQueryValueW(data.data(), query.c_str(), &value, &length) || !length)
        {
            return {};
        }
        return static_cast<const wchar_t*>(value);
    };
    const auto description = field(L"FileDescription");
    std::wcout << path << L" - " << description << L'\n';
    if (debug)
    {
        return description != product + L" Debug Build (" + target + L")" || !field(L"LegalCopyright").empty() ||
               !field(L"ProductVersion").empty();
    }

    return description.empty() || field(L"ProductName") != product || field(L"CompanyName") != company ||
           field(L"Author") != author || field(L"InternalName") != target ||
           field(L"OriginalFilename") != std::filesystem::path(path).filename().wstring() ||
           field(L"LegalCopyright") != copyright || field(L"FileVersion") != version + L".0" ||
           field(L"ProductVersion") != version || field(L"Comments") != homepage + L" (" + config + L")";
}
