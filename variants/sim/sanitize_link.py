# env:native_firmware_sanitize: the sanitizers on the link line too (build_flags
# reach only the compiler), so the test binary carries their runtime.
Import("env")
env.Append(LINKFLAGS=["-fsanitize=address,undefined"])
