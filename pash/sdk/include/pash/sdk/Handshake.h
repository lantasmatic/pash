/**
 * @file Handshake.h
 * @brief The version handshake between host and plugin (ARCHITECTURE.md §9.3).
 */

#pragma once

#include "pash/sdk/Version.h"

#include <cstdint>
#include <cstring>
#include <type_traits>

/**
 * @brief The class name every plugin exports through cloader.
 * @details The factory symbol is therefore always Cloader_NewLoadableInstance_PashPlugin. Plugins are opened with
 * RTLD_LOCAL and symbols are looked up per handle, so the identical name in every plugin never clashes.
 */
#define PASH_PLUGIN_CLASS_NAME "PashPlugin"

namespace pash::sdk
{

class Plugin;

/**
 * @brief "PASH" in little-endian byte order.
 */
inline constexpr std::uint32_t kHandshakeMagic = 0x48534150u;

/**
 * @brief Passed by the host through cloader's `void* args`, checked inside the plugin before any C++ object crosses
 * the boundary.
 * @details Standard-layout on purpose: an incompatible plugin can still read the host's fields and report its own.
 * New fields may only be appended, together with a minor version bump.
 * @ingroup sdk_api
 */
struct PashHandshake
{
    // ---------- written by the host
    std::uint32_t magic;    ///< kHandshakeMagic.
    std::uint32_t size;     ///< sizeof(PashHandshake) as compiled into the host.
    std::uint32_t apiMajor; ///< Host's PASH_SDK_API_MAJOR.
    std::uint32_t apiMinor; ///< Host's PASH_SDK_API_MINOR.
    const char* abiTag;     ///< Host's PASH_ABI_TAG.

    // ---------- written by the plugin
    std::uint32_t outApiMajor; ///< Plugin's PASH_SDK_API_MAJOR.
    std::uint32_t outApiMinor; ///< Plugin's PASH_SDK_API_MINOR.
    const char* outAbiTag;     ///< Plugin's PASH_ABI_TAG. Points into the plugin: copy before unloading.
    const char* outError;      ///< Why the plugin refused, or null. Points into the plugin: copy before unloading.
    Plugin* outPlugin;         ///< The typed instance; the host never dynamic_casts across libraries (§9.4).
};

static_assert(std::is_standard_layout_v<PashHandshake>, "PashHandshake must stay a C-layout struct");

namespace detail
{

// These helpers have internal linkage (static) on purpose: each binary must run its own copy, compiled with its own
// version macros. An exported inline function could be interposed by the host's copy, defeating the check.

/**
 * @brief Handshake as filled in by the host.
 */
static inline PashHandshake MakeHostHandshake() noexcept
{
    return PashHandshake{
        kHandshakeMagic,
        sizeof(PashHandshake),
        PASH_SDK_API_MAJOR,
        PASH_SDK_API_MINOR,
        PASH_ABI_TAG,
        0,
        0,
        nullptr,
        nullptr,
        nullptr,
    };
}

/**
 * @brief Check the host's handshake against a plugin's versions and record the plugin's side.
 * @return Null if compatible, otherwise a static description of the mismatch (also stored in outError).
 */
static inline const char* CheckHandshake(PashHandshake* handshake, std::uint32_t apiMajor, std::uint32_t apiMinor,
                                         const char* abiTag) noexcept
{
    if (!handshake || handshake->magic != kHandshakeMagic || handshake->size < sizeof(PashHandshake))
    {
        // An unknown or older host: its struct may be smaller than ours, so nothing is written back.
        return "unrecognised host handshake";
    }

    handshake->outApiMajor = apiMajor;
    handshake->outApiMinor = apiMinor;
    handshake->outAbiTag = abiTag;

    const char* error = nullptr;
    if (handshake->apiMajor != apiMajor)
    {
        error = "incompatible SDK API major version";
    }
    else if (apiMinor > handshake->apiMinor)
    {
        error = "plugin needs a newer SDK API minor version";
    }
    else if (!handshake->abiTag || std::strcmp(handshake->abiTag, abiTag) != 0)
    {
        error = "built with a different compiler, standard library or configuration";
    }
    handshake->outError = error;
    return error;
}

/**
 * @brief Check the host's handshake against this binary's own versions.
 */
static inline bool Accept(PashHandshake* handshake) noexcept
{
    return CheckHandshake(handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR, PASH_ABI_TAG) == nullptr;
}

} // namespace detail

} // namespace pash::sdk
