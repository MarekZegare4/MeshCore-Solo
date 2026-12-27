# Releasing Solo firmware

Before the tag:

- `dev` is green on GitHub: the tests, every Solo firmware, the simulators.
- `tools/hwtest.py` on a Wio Tracker L1 and L2, each backed up first.
- An update from the last release on a device: settings, contacts, channels
  and the key all kept.
- The commits since the last release read through once more.

Then:

1. Add the notes for the new version at the top of `release-notes.md`.
2. Push a `v*` tag (e.g. `v1.29`). [Build Solo Firmwares](./.github/workflows/build-solo-firmwares.yml)
   builds every `*_solo_dual` and `*_solo_lvgl` environment in `solo/` with
   `FIRMWARE_VERSION` set to the tag, runs the tests, and only when all of it
   passed opens a **draft** release with:
   - `.uf2` + `-ota.zip` (DFU package) for nRF52 boards;
   - `-merged.bin` (flash at `0x0`) for ESP32 boards;
   - `-ota.bin` (app image) for the `*_solo_lvgl` boards — what their
     Settings › System › Firmware update downloads;
   - `solo-sim-wasm.zip`, the simulators ([Build Solo Sim](./.github/workflows/build-solo-sim.yml));
   - `solo.py`, `tools/solo` in one file ([`tools/onefile.py`](./tools/onefile.py)).
3. Paste the notes into the draft and publish it. Only a published,
   non-prerelease release is what devices and the website see as the latest:
   the on-device update reads `releases/latest`, and the website's simulator
   is refreshed from its `solo-sim-wasm.zip`.

After it is published, keep that release's files for the update test:
`test/fixtures/releases/make.sh <tag>`, and the tag in the list at the end of
`test/test_firmware_update/test_firmware_update.cpp`.

The upstream `companion-v*`, `repeater-v*` and `room-server-v*` tags still
build the stock firmwares through their own workflows.
