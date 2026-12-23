/**
 * @file Transaction.h
 * @brief All-or-nothing changes to a vault (ARCHITECTURE.md §5.3, step 6).
 */

#pragma once

#include "pash/core/Export.h"
#include "pash/core/Vault.h"

#include <cstdint>

namespace pash::core
{

/**
 * @brief Snapshots a vault and restores it unless committed.
 * @details The shell wraps every `Write` command in one: if the command throws or fails, the destructor (or Rollback())
 * restores the snapshot, so a vault is never left half-changed. The dispatcher saves before Commit() so a save failure
 * can roll back too.
 * @code
 * core::Transaction transaction(vault);
 * vault.CreateGroup(core::VaultPath::Parse("/work"));
 * vault.CreateEntry(core::VaultPath::Parse("/work/demo"));
 * transaction.Commit(); // Keep both changes in memory. An earlier exception restores the snapshot.
 * @endcode
 * Rolling back replaces the whole tree, so node references taken during the transaction become invalid.
 * @ingroup core_api
 */
class PASH_CORE_API Transaction
{
public:
    /**
     * @brief Take a deep-copy snapshot of the vault, which must outlive the transaction.
     */
    explicit Transaction(Vault& vault);

    /**
     * @brief Rolls back unless Commit() or Rollback() was called.
     */
    ~Transaction();

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    /**
     * @brief Whether the vault changed since the transaction began. Always false after a rollback.
     */
    bool Changed() const noexcept;

    /**
     * @brief Keep the changes and drop the snapshot. Does nothing if already finished.
     */
    void Commit() noexcept;

    /**
     * @brief Restore the snapshot now. Does nothing if already finished.
     */
    void Rollback() noexcept;

    /**
     * @brief Whether neither Commit() nor Rollback() has been called yet.
     */
    bool Active() const noexcept;

private:
    Vault& _vault;
    Vault _snapshot;
    std::uint64_t _startRevision;
    bool _active = true;
    bool _rolledBack = false;
};

} // namespace pash::core
