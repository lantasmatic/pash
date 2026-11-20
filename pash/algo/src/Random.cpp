#include "pash/algo/Random.h"

#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <bcrypt.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#else
#include <cerrno>

#include <sys/random.h>
#endif

namespace pash::algo
{

void RandomBytes(std::span<std::byte> out)
{
#if defined(_WIN32)
    auto* cursor = reinterpret_cast<PUCHAR>(out.data());
    std::size_t remaining = out.size();
    while (remaining > 0)
    {
        // BCryptGenRandom takes a ULONG length.
        const ULONG chunk = remaining > 0x10000000u ? 0x10000000u : static_cast<ULONG>(remaining);
        const NTSTATUS status = BCryptGenRandom(nullptr, cursor, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (!BCRYPT_SUCCESS(status))
        {
            throw std::system_error(static_cast<int>(status), std::system_category(), "BCryptGenRandom failed");
        }
        cursor += chunk;
        remaining -= chunk;
    }
#elif defined(__APPLE__)
    // arc4random_buf cannot fail.
    arc4random_buf(out.data(), out.size());
#else
    std::size_t filled = 0;
    while (filled < out.size())
    {
        const ssize_t count = getrandom(out.data() + filled, out.size() - filled, 0);
        if (count < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            throw std::system_error(errno, std::generic_category(), "getrandom failed");
        }
        filled += static_cast<std::size_t>(count);
    }
#endif
}

} // namespace pash::algo
