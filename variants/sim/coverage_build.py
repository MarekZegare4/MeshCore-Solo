# tools/coverage.py: every source counted as it runs. An extra script and not
# build_flags, which reach only the compiler: the linker needs it as well.
Import("env")
env.Append(CCFLAGS=["--coverage"], LINKFLAGS=["--coverage"], CPPDEFINES=["COVERAGE"])
