// A shared library with the plugin suffix but no PashPlugin entry point.

extern "C" int PashTestNotAPlugin()
{
    return 42;
}
