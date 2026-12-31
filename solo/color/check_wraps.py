# A linker wrap (-Wl,--wrap=f) whose __wrap_f the linker moved off its code: with
# each function's constants beside it (-mtext-section-literals) that happens when
# f is called in the file __wrap_f is in, and the board restarts in a loop. An
# Xtensa function begins with `entry` (its first byte is 0x36); a build where one of
# these doesn't stops here.
import re
import subprocess
Import("env")

def check(source, target, env):
    elf = str(target[0])
    prefix = re.sub(r"gcc$", "", env.subst("$CC"))
    def run(tool, *args):
        return subprocess.run([prefix + tool, *args, elf], capture_output=True, text=True, check=True, env=env["ENV"]).stdout
    found = re.findall(r"^([0-9a-f]+) [Tt] (__wrap_\w+)$", run("nm"), re.M)
    bad = []
    for at, name in found:
        dump = run("objdump", "-s", "--start-address=0x" + at, "--stop-address=%#x" % (int(at, 16) + 4))
        if not re.search(r"^ %s 36" % at, dump, re.M):
            bad.append(name)
    if bad or not found:
        print("check_wraps: not at a function's beginning: " + (", ".join(bad) or "none found"))
        return 1
    print("check_wraps: %d in place" % len(found))

env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check)
