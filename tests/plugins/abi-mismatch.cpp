// Pretends to be built by another toolchain: the handshake must reject it by its ABI tag (ARCHITECTURE.md §9.3).

#include <pash/sdk/sdk.h>

namespace
{

class NeverLoadedPlugin final : public pash::sdk::Plugin
{
public:
    pash::sdk::PluginInfo Info() const override
    {
        return { "test-abi-mismatch", "1.0.0", "Must never be loaded" };
    }

    void Register(pash::sdk::Registrar&) override
    {
    }
};

} // namespace

DECLARE_CLOADER_NEW_INSTANCE(PashPlugin)
{
    auto* handshake = static_cast<pash::sdk::PashHandshake*>(args);
    if (pash::sdk::detail::CheckHandshake(
            handshake, PASH_SDK_API_MAJOR, PASH_SDK_API_MINOR,
            "othercompiler/otherstdlib/std0/cli11-0/sdk" PASH_DETAIL_STRINGIFY(PASH_SDK_API_MAJOR)) != nullptr)
    {
        return nullptr;
    }
    pash::sdk::Plugin* plugin = new NeverLoadedPlugin();
    handshake->outPlugin = plugin;
    return plugin;
}

DECLARE_CLOADER_DELETE_INSTANCE(PashPlugin)
{
    delete instance;
}
