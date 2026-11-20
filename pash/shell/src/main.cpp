#include "Shell.h"

#include <exception>
#include <iostream>

int main(int argc, char* argv[])
{
    int code = 1;
    pash::shell::Shell shell;
    try
    {
        code = shell.Run(argc, argv);
    }
    catch (const std::exception& e)
    {
        std::cerr << "pash: fatal: " << e.what() << '\n';
    }
    catch (...)
    {
        std::cerr << "pash: fatal: unknown error\n";
    }
    // Explicit, before static destruction: plugins must be unloaded while cloader's state is still alive.
    shell.Shutdown();
    return code;
}
