# env:native_firmware_sanitize: the sanitizers on the link line too (build_flags
# reach only the compiler), so the test binary carries their runtime.
Import("env")
env.Append(LINKFLAGS=["-fsanitize=address,undefined"])

# RadioLib copies 0 bytes from a null pointer for a command without data
# (Module::SPItransferStream): harmless, and not ours to change. That one check
# is off in its own sources only.
for lib in env.GetLibBuilders():
    if lib.name == "RadioLib":
        lib.env.Append(CCFLAGS=["-fno-sanitize=nonnull-attribute"])
