#include <pash/core/Vault.h>
#include <pash/sdk/Ui.h>

#include <doctest/doctest.h>

using namespace pash;

TEST_CASE("node labels: a slash after groups, the root as /")
{
    core::Vault vault;
    vault.CreateEntry(core::VaultPath::Parse("/work/my entry"));
    const core::Node& work = vault.Get(core::VaultPath::Parse("/work"));
    const core::Node& entry = vault.Get(core::VaultPath::Parse("/work/my entry"));

    CHECK(sdk::ui::NodeLabel(vault.Root()) == "/");
    CHECK(sdk::ui::NodeLabel(work) == "work/");
    CHECK(sdk::ui::NodeLabel(entry) == "my entry");
    CHECK(sdk::ui::PathLabel(vault.Root()) == "/");
    CHECK(sdk::ui::PathLabel(work) == "/work/");
    CHECK(sdk::ui::PathLabel(entry) == "/work/my entry");
    CHECK(sdk::ui::NodeStyle(work) == console::styles::Group);
    CHECK(sdk::ui::NodeStyle(entry) == console::styles::Entry);
}
