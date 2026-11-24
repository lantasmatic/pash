/**
 * @file Wipe.h
 * @brief Private, best-effort erasing of the console's own transient buffers (decoded input, paste text, edit
 * buffers, frames that showed a secret). Secrets themselves belong in the caller's SecretSink.
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace pash::console::detail
{

/**
 * @brief Overwrite memory with zeros through volatile writes, so the compiler cannot drop the stores.
 */
inline void Wipe(void* data, std::size_t size) noexcept
{
    volatile unsigned char* bytes = static_cast<volatile unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[i] = 0;
    }
}

/**
 * @brief Overwrite a string's whole buffer, unused capacity included, then empty it.
 */
template <class String>
void WipeString(String& text) noexcept
{
    // Growing to the capacity never reallocates and makes the whole buffer addressable.
    text.resize(text.capacity());
    Wipe(text.data(), text.size());
    text.clear();
}

/**
 * @brief Append to a string without leaving a copy behind when it grows: the old buffer is wiped.
 */
inline void AppendWiped(std::string& text, std::string_view more)
{
    if (text.size() + more.size() > text.capacity())
    {
        std::string grown;
        grown.reserve(std::max(text.capacity() * 2, text.size() + more.size()));
        grown.append(text);
        text.swap(grown);
        WipeString(grown);
    }
    text.append(more);
}

/**
 * @brief An allocator that wipes memory before releasing it, so buffers that grow or die leave no copy behind.
 * @note A short string kept inside the object (small string optimisation) is not allocated: owners wipe it too.
 */
template <class T>
struct WipingAllocator
{
    using value_type = T;

    WipingAllocator() noexcept = default;

    template <class U>
    WipingAllocator(const WipingAllocator<U>&) noexcept
    {
    }

    T* allocate(std::size_t count)
    {
        return std::allocator<T>{}.allocate(count);
    }

    void deallocate(T* pointer, std::size_t count) noexcept
    {
        Wipe(pointer, count * sizeof(T));
        std::allocator<T>{}.deallocate(pointer, count);
    }

    friend bool operator==(const WipingAllocator&, const WipingAllocator&) noexcept
    {
        return true;
    }
};

/// A string whose buffers are wiped when released. Wipe it explicitly before it dies, for the inline buffer.
using WipedString = std::basic_string<char, std::char_traits<char>, WipingAllocator<char>>;

/**
 * @brief Wipes a string when it goes out of scope.
 */
template <class String>
class ScopedWipe
{
public:
    explicit ScopedWipe(String& text) noexcept : _text(text)
    {
    }

    ~ScopedWipe()
    {
        WipeString(_text);
    }

    ScopedWipe(const ScopedWipe&) = delete;
    ScopedWipe& operator=(const ScopedWipe&) = delete;

private:
    String& _text;
};

} // namespace pash::console::detail
