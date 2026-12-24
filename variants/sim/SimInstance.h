#pragma once

#include <cstdint>

// Per-instance "salt" for the sim build.
//
// A page can load the same compiled companion_radio.wasm/js several times
// (web/mesh.html): MODULARIZE gives each MeshCoreSim() call its own globals
// and linear memory. Nothing compiled in can tell the instances apart, so the
// host page passes a tag on the Module config object (e.g.
// MeshCoreSim({ simInstanceTag: 'A' })), read back here at runtime. Call this
// only from setup()-time code, never from a global constructor: those run
// before the Module config is reachable.
//
// Used where two instances must not look the same:
//   1. SimRNG::begin() / SimRadio::getRngSeed(): same second, same `this` in
//      identically laid-out memories, so without it both devices could get
//      the same Ed25519 identity.
//   2. SimFS.h's sim_fs_mount_idbfs(): an IndexedDB database per instance.
//
// Native, and a wasm build with no simInstanceTag: salt 0.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>

inline uint32_t sim_instance_salt() {
  return (uint32_t)EM_ASM_INT({
    var t = (typeof Module !== 'undefined' && Module['simInstanceTag']) ? Module['simInstanceTag'] : '';
    var h = 2166136261;   // FNV-1a, plain JS numbers (>>> 0 keeps it unsigned 32-bit)
    for (var i = 0; i < t.length; i++) {
      h = h ^ t.charCodeAt(i);
      h = (h * 16777619) >>> 0;
    }
    return h >>> 0;
  });
}

// One random value per browser session from the host page: `simEntropy` on the
// Module config object, from crypto.getRandomValues(). The salt above is the
// same for every visitor whose page boots the same tag, time(NULL) repeats
// within a second, and addresses inside a wasm sandbox are deterministic, so
// without this two visitors arriving in the same second get the same Ed25519
// identity (seen with the site's relay bridge). 0 when the page gives none.
inline uint32_t sim_instance_entropy() {
  return (uint32_t)EM_ASM_INT({
    return (typeof Module !== 'undefined' && Module['simEntropy']) ? (Module['simEntropy'] >>> 0) : 0;
  });
}
#else
inline uint32_t sim_instance_salt() { return 0; }
inline uint32_t sim_instance_entropy() { return 0; }
#endif
