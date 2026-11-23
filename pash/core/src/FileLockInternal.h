/**
 * @file FileLockInternal.h
 * @brief The platform half of FileLock.
 */

#pragma once

#include "pash/core/FileLock.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>

namespace pash::core::detail
{

inline constexpr std::intptr_t kNoLock = -1;

/**
 * @brief Open the file and lock it, polling until the timeout. Returns the handle.
 * @throws BusyError, NotFound, IoError As FileLock::Acquire().
 */
std::intptr_t AcquireLock(const std::filesystem::path& file, LockMode mode, std::chrono::milliseconds timeout);

/**
 * @brief Unlock and close a handle returned by AcquireLock().
 */
void ReleaseLock(std::intptr_t handle) noexcept;

/**
 * @brief How long to sleep between attempts: short, but never past the deadline.
 */
inline std::chrono::milliseconds PollInterval(std::chrono::steady_clock::time_point deadline) noexcept
{
    using namespace std::chrono;
    const auto left = duration_cast<milliseconds>(deadline - steady_clock::now());
    return std::clamp(left, milliseconds(1), milliseconds(20));
}

} // namespace pash::core::detail
