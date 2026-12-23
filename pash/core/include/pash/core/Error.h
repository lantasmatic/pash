/**
 * @file Error.h
 * @brief Errors thrown by the core library.
 */

#pragma once

#include "pash/core/Export.h"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <system_error>

namespace pash::core
{

/**
 * @brief Base class of all errors thrown by the core library.
 * @details Every core error type is exported and has an out-of-line destructor (its key function), so there is exactly
 * one vtable and typeinfo per process and plugins can throw or catch it by type across library boundaries
 * (ARCHITECTURE.md §9.1). Messages are lowercase, quote paths and names, and never contain field values.
 * @ingroup core_api
 */
class PASH_CORE_API Error : public std::runtime_error
{
public:
    explicit Error(const std::string& message);
    ~Error() override;
};

// ---- the model -----------------------------------------------------------------------------------------------------

/**
 * @brief A group, entry, field, file or vault does not exist.
 */
class PASH_CORE_API NotFound : public Error
{
public:
    explicit NotFound(const std::string& message);
    ~NotFound() override;
};

/**
 * @brief A group, entry or field of that name already exists, or a vault already exists in that directory.
 */
class PASH_CORE_API AlreadyExists : public Error
{
public:
    explicit AlreadyExists(const std::string& message);
    ~AlreadyExists() override;
};

/**
 * @brief A name or path breaks the naming rules (Names.h).
 */
class PASH_CORE_API InvalidName : public Error
{
public:
    explicit InvalidName(const std::string& message);
    ~InvalidName() override;
};

/**
 * @brief A field value breaks the value rules (Names.h), or a parameter is out of range.
 */
class PASH_CORE_API InvalidValue : public Error
{
public:
    explicit InvalidValue(const std::string& message);
    ~InvalidValue() override;
};

/**
 * @brief The path names an entry where a group is needed.
 */
class PASH_CORE_API NotAGroup : public Error
{
public:
    explicit NotAGroup(const std::string& message);
    ~NotAGroup() override;
};

/**
 * @brief The path names a group where an entry is needed.
 */
class PASH_CORE_API NotAnEntry : public Error
{
public:
    explicit NotAnEntry(const std::string& message);
    ~NotAnEntry() override;
};

/**
 * @brief A non-empty group was removed without asking for a recursive removal.
 */
class PASH_CORE_API NotEmpty : public Error
{
public:
    explicit NotEmpty(const std::string& message);
    ~NotEmpty() override;
};

/**
 * @brief An operation the model never allows: changing the root, moving a group into its own subtree, nesting deeper
 * than kMaxDepth, or a vault too large to save.
 */
class PASH_CORE_API InvalidOperation : public Error
{
public:
    explicit InvalidOperation(const std::string& message);
    ~InvalidOperation() override;
};

// ---- storage -------------------------------------------------------------------------------------------------------

/**
 * @brief The password is wrong or the vault is corrupted. Telling the two apart without the key is impossible by
 * design.
 */
class PASH_CORE_API AuthError : public Error
{
public:
    explicit AuthError(const std::string& message);
    ~AuthError() override;
};

/**
 * @brief A file is not in the expected format: not a pash vault, an unsupported version, or malformed XML.
 */
class PASH_CORE_API FormatError : public Error
{
public:
    /**
     * @param message What went wrong.
     * @param line The 1-based line of the problem in a text format, or 0. It is prefixed to the message.
     */
    explicit FormatError(const std::string& message, std::size_t line = 0);
    ~FormatError() override;

    /**
     * @brief The 1-based line of the problem, or 0 if it has none.
     */
    std::size_t Line() const noexcept;

private:
    std::size_t _line;
};

/**
 * @brief An operating-system call on a file failed.
 */
class PASH_CORE_API IoError : public Error
{
public:
    /**
     * @param message What went wrong.
     * @param code The system error, if any; its message is appended. Only std::generic_category() and
     * std::system_category() are used, so codes compare correctly across libraries.
     */
    explicit IoError(const std::string& message, std::error_code code = {});
    ~IoError() override;

    std::error_code Code() const noexcept;

private:
    std::error_code _code;
};

/**
 * @brief Another process holds the vault lock.
 */
class PASH_CORE_API BusyError : public Error
{
public:
    explicit BusyError(const std::string& message);
    ~BusyError() override;
};

/**
 * @brief The vault changed on disk since it was opened, so nothing was saved.
 * @details Every pash writer holds the exclusive lock, so this means something else wrote the file, such as a manual
 * `git checkout`. Reload and run the command again.
 */
class PASH_CORE_API ConflictError : public BusyError
{
public:
    explicit ConflictError(const std::string& message);
    ~ConflictError() override;
};

} // namespace pash::core
