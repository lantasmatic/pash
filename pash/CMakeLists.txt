add_subdirectory(algo)    # crypto primitives (static)
add_subdirectory(core)    # vault model and storage; uses algo
add_subdirectory(console) # terminal I/O; standalone
add_subdirectory(sdk)     # plugin API; uses core, console
add_subdirectory(shell)   # the pash executable; uses sdk
