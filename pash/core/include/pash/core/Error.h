/**
 * @file Error.h
 * @brief Errors thrown by the core library.
 */

#pragma once

#include "pash/core/Export.h"

#include <stdexcept>
#include <string>

namespace pash::core
{

/**
 * @brief Base class of all errors thrown by the core library.
 * @details Every core error type is exported and has an out-of-line destructor (its key function), so there is exactly
 * one vtable and typeinfo per process and plugins can throw or catch it by type across library boundaries
 * (ARCHITECTURE.md §9.1).
 */
class PASH_CORE_API Error : public std::runtime_error
{
public:
    explicit Error(const std::string& message);
    ~Error() override;
};

/**
 * @brief A group, entry or field does not exist.
 */
class PASH_CORE_API NotFound : public Error
{
public:
    explicit NotFound(const std::string& message);
    ~NotFound() override;
};

} // namespace pash::core
