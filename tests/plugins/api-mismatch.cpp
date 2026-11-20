// Pretends to be built against the next SDK API major version: the handshake must reject it before any C++ object
// crosses the boundary (ARCHITECTURE.md §9.3).

#include <pash/sdk/sdk.h>

namespace
{

class NeverLoadedPlugin final : public pash::sdk::Plugin
{
public:
    pash::sdk::PluginInfo Info() const override
    {
        return { "test-api-mismatch", "1.0.0", "Must never be loaded" };
    }

    void Register(pash::sdk::Registrar&) override
    {
    }
};

} // namespace

DECLARE_CLOADER_NEW_INSTANCE(PashPlugin)
{
    auto* handshake = static_cast<pash::sdk::PashHandshake*>(args);
    if (pash::sdk::detail::CheckHandshake(handshake, PASH_SDK_API_MAJOR + 1, 0, PASH_ABI_TAG) != nullptr)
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
