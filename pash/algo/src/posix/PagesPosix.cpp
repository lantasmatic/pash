// The POSIX implementation. Every platform compiles this file; it is empty on Windows.
#ifdef PASH_PLATFORM_POSIX

#include "pash/algo/detail/Pages.h"

#include "Internal.h"

#include <new>

#include <sys/mman.h>
#include <unistd.h>

#if !defined(MAP_ANONYMOUS) && defined(MAP_ANON)
#define MAP_ANONYMOUS MAP_ANON
#endif

namespace pash::algo::detail
{

namespace
{

std::size_t PageSize() noexcept
{
    const long size = sysconf(_SC_PAGESIZE);
    return size > 0 ? static_cast<std::size_t>(size) : 4096;
}

} // namespace

Pages::Pages(std::size_t minimumBytes)
{
    if (minimumBytes == 0)
    {
        return;
    }

    const std::size_t capacity = RoundUpToPages(minimumBytes, PageSize());
    // Anonymous mappings are zero-filled.
    void* data = mmap(nullptr, capacity, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (data == MAP_FAILED)
    {
        throw std::bad_alloc();
    }

#ifdef MADV_DONTDUMP
    // Linux: leave the pages out of core dumps, in case the process hardening that disables them was undone.
    // Best effort, like the lock.
    (void)madvise(data, capacity, MADV_DONTDUMP);
#endif

    // Best effort: fails with ENOMEM or EPERM under a low RLIMIT_MEMLOCK, and the buffer still works.
    _locked = mlock(data, capacity) == 0;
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
        (void)munlock(_data, _capacity);
    }
    (void)munmap(_data, _capacity);
    _data = nullptr;
    _capacity = 0;
    _locked = false;
}

} // namespace pash::algo::detail

#endif // defined(PASH_PLATFORM_POSIX)
