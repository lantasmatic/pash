#include <cstdint>

// On macOS, dlclose can skip Clang's ASan destructor in __mod_term_func. This leaves ASan
// pointing into an unmapped plugin when the next shell loads it. Register the same cleanup
// through __cxa_atexit instead. The per-image flag makes a second unregister a no-op.
extern "C" std::uintptr_t ___asan_globals_registered;
extern "C" void __asan_unregister_image_globals(std::uintptr_t* flag);

__attribute__((destructor)) static void UnregisterPluginGlobals()
{
    __asan_unregister_image_globals(&___asan_globals_registered);
}
