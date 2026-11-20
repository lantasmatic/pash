#include "pash/algo/Wipe.h"

#include <monocypher.h>

namespace pash::algo
{

void SecureWipe(void* data, std::size_t size) noexcept
{
    if (data && size > 0)
    {
        crypto_wipe(data, size);
    }
}

} // namespace pash::algo
