#include "pash/core/Transaction.h"

#include <utility>

namespace pash::core
{

Transaction::Transaction(Vault& vault) : _vault(vault), _snapshot(vault), _startRevision(vault.Revision())
{
}

Transaction::~Transaction()
{
    Rollback();
}

bool Transaction::Changed() const noexcept
{
    return !_rolledBack && _vault.Revision() != _startRevision;
}

void Transaction::Commit() noexcept
{
    if (!_active)
    {
        return;
    }
    _active = false;
    _snapshot = Vault(); // drop it now; its values are wiped
}

void Transaction::Rollback() noexcept
{
    if (!_active)
    {
        return;
    }
    _active = false;
    _rolledBack = true;
    _vault = std::move(_snapshot);
}

bool Transaction::Active() const noexcept
{
    return _active;
}

} // namespace pash::core
