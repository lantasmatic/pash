// The Windows implementation. Every platform compiles this file; it is empty elsewhere.
#ifdef PASH_PLATFORM_WINDOWS

#include "pash/algo/detail/Pages.h"

#include "Internal.h"

#include <new>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pash::algo::detail
{

namespace
{

std::size_t PageSize() noexcept
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwPageSize;
}

} // namespace

Pages::Pages(std::size_t minimumBytes)
{
    if (minimumBytes == 0)
    {
        return;
    }

    const std::size_t capacity = RoundUpToPages(minimumBytes, PageSize());
    // Committed pages are zero-filled.
    void* data = VirtualAlloc(nullptr, capacity, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!data)
    {
        throw std::bad_alloc();
    }

    // Best effort: limited by the process's minimum working set size, and the buffer still works without it.
    _locked = VirtualLock(data, capacity) != 0;
    _data = static_cast<std::byte*>(data);
    _capacity = capacity;
}

void Pages::Release() noexcept
{
    if (!_data)
    {
        return;
    }
    if (_locked)
    {
        (void)VirtualUnlock(_data, _capacity);
    }
    (void)VirtualFree(_data, 0, MEM_RELEASE);
    _data = nullptr;
    _capacity = 0;
    _locked = false;
}

} // namespace pash::algo::detail

#endif // defined(PASH_PLATFORM_WINDOWS)
