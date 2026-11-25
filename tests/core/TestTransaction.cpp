#include <pash/core/Transaction.h>

#include <doctest/doctest.h>

#include <stdexcept>

using namespace pash;
using core::Transaction;
using core::Vault;
using core::VaultPath;

namespace
{

VaultPath P(std::string_view text)
{
    return VaultPath::Parse(text);
}

} // namespace

TEST_CASE("a transaction rolls back unless committed")
{
    Vault vault;
    vault.CreateEntry(P("/a"));
    vault.SetField(P("/a"), "password", "old");

    {
        Transaction transaction(vault);
        CHECK(transaction.Active());
        CHECK_FALSE(transaction.Changed());
        vault.CreateEntry(P("/b"));
        vault.SetField(P("/a"), "password", "new");
        vault.SetNote(P("/a"), "a note");
        CHECK(transaction.Changed());
    }
    CHECK(vault.Find(P("/b")) == nullptr);
    CHECK(vault.GetField(P("/a"), "password").value == "old");
    CHECK(vault.GetEntry(P("/a")).Note().empty());

    {
        Transaction transaction(vault);
        vault.SetField(P("/a"), "password", "kept");
        transaction.Commit();
        CHECK_FALSE(transaction.Active());
        CHECK(transaction.Changed());
        transaction.Rollback(); // finished: does nothing
    }
    CHECK(vault.GetField(P("/a"), "password").value == "kept");
}

TEST_CASE("an unchanged transaction reports no change")
{
    Vault vault;
    Transaction transaction(vault);
    transaction.Commit();
    CHECK_FALSE(transaction.Changed());
}

TEST_CASE("an exception rolls the vault back")
{
    Vault vault;
    vault.CreateEntry(P("/work/github"));
    try
    {
        Transaction transaction(vault);
        vault.Remove(P("/work"), true);
        throw std::runtime_error("the command failed");
    }
    catch (const std::runtime_error&)
    {
    }
    CHECK(vault.Find(P("/work/github")) != nullptr);
    CHECK(vault.GetEntry(P("/work/github")).Parent()->Parent() == &vault.Root());
}

TEST_CASE("an explicit rollback restores the snapshot and reports no change")
{
    Vault vault;
    Transaction transaction(vault);
    vault.CreateGroup(P("/g"));
    transaction.Rollback();
    CHECK_FALSE(transaction.Changed());
    CHECK(vault.Root().Empty());
    transaction.Commit(); // finished: does nothing
    CHECK(vault.Root().Empty());
}
