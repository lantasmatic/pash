#include "pash/sdk/Plugin.h"

namespace pash::sdk
{

Registrar::~Registrar() = default;

Plugin::~Plugin() = default;

void Plugin::Shutdown() noexcept
{
}

} // namespace pash::sdk
