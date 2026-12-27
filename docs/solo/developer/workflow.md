# How a change goes

[Go back](../README.md)

Most of Solo's bugs were not hard ones: they were a board, a screen state or
an old file nobody thought of. These steps are there to think of them.

### The steps

1. **Scope.** Before the code, go through the list below and note what the
   change touches.
2. **Test first.** For a bug, a test that fails because of it, then the fix.
   If the computer can't show it, a test in `tools/hwtest.py`; if neither
   can, the commit message says how it was checked.
3. **Fix the cause,** in the shared code (`ui-core/`) when both interfaces
   have it.
4. **`python3 tools/check.py`** passes: about half a minute. Add
   `--build <env>` for a firmware of a board the change is for: its size is
   shown next to the known one (`tools/firmware_sizes.txt`).
   After a change in `ui-new/` or `ui-core/` also an ESP32 with buttons
   (`Heltec_v3_button_companion_solo_dual`): the nRF52 builds and the L2 link
   what it may not.
5. **Read your own diff** against the list once more. Passing tests only
   cover what somebody thought of testing.
6. **On hardware,** when you have it: `tools/hwtest.py --only <test>`.
7. **The commit message** says what changed and why, what was checked, and
   what was not.

### What to think of

- **Both interfaces:** `ui-new` and `ui-lvgl`, and their row in the
  [feature matrix](./feature-matrix.md).
- **Other boards:** nRF52, ESP32 with SPIFFS, the L2; no GPS, no joystick, one
  button, e-ink.
- **The screen off or locked:** does it still work, and does the screen stay
  off?
- **Files:** one written by an older version, no room left, power lost half
  way, an older firmware put back.
- **There and back:** a value `get` returns must be one `set` takes; also when
  it is empty, too long or out of range. The configurator's backup relies on it.
- **The app:** the same codes and replies as upstream; Bluetooth and USB at
  once.
- **Long work:** the watchdog, the loop's stack (6 KB on nRF52), "Please wait".
- **Something removed** (a contact, a channel): who else keeps its number?
- **Words:** texts marked for translation, `docs/solo/` updated, the comments
  around the change still true.

### What is checked, and when

| When | What |
| --- | --- |
| Before a commit | `tools/check.py`: translations, board descriptions, the simulator's sources, the docs' links and flags, compiler warnings, the native tests, the host tools (`tools/solo`, `hwtest.py` and the others) against the whole firmware running as a program |
| Push to `dev`, pull request | The same, the tests again under the sanitizers, random keys on every screen size (`test_firmware_walk`) and a random finger on the Wio Tracker L2's (`test_lvgl_walk`), its screens used as a person does (`test_lvgl_screens`), every Solo firmware, with a warning when one grew by 4 KB or is 95 % full, and the simulators |
| A `v*` tag | All of it; the draft release is made only if everything passed |
| Before a tag, by hand | See [Releasing](../../../RELEASE.md) |

The [configurator's](https://solo.marekzegarek.com/configure.html) own tests
are in its repository (meshcore-solo-site, `tests/`), some of them against this
firmware's `dev`: they run there on every push and once a week. After changing a
frame, a CLI reply or the backup's format, run them with the program built here:
`pio run -e sim_device`, then `node tests/run.mjs dev-` there.

`python3 tools/coverage.py` (two minutes) measures which lines the tests run;
GitHub puts the same table on the page of each run of *Run Unit Tests*, every
line in its `coverage` file. It shows where no test looks. There is no
percentage to reach: a line that ran isn't yet a line checked.

### Tables in the docs

Some are written by the tools: the boards and their features
([Hardware](../hardware.md)) from each `board.toml`, the device tests
([tools](../../../tools/README.md)) from `hwtest.py`. After a change there run
`python3 tools/check.py --update-docs`. [Settings keys](../settings-keys.md) is
written by hand; a key without its row, or with other choices than the
firmware's, fails the check.

### Compiler warnings

The firmware builds hide warnings, upstream's being many. `tools/check.py`
reads Solo's code with them on and compares with `tools/known_warnings.txt`,
the ones there were at the start. A new one fails the check: fix it, don't
add it to the list. After fixing old ones,
`python3 tools/check.py --update-warnings` makes the list shorter.

It needs the simulator's compiler ([`build_wasm.sh`](../../../variants/sim/build_wasm.sh)
says how to install it) and the LVGL sources, which a build of the L2
fetches. Without them it says it skipped; GitHub checks them anyway.
