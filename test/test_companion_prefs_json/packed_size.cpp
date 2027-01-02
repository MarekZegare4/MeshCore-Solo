// How many bytes the settings' fields take without the padding between them
// (test_companion_prefs_json.cpp). A second NodePrefs, packed, in a namespace of
// its own; what NodePrefs.h includes comes first, as it is.
#include "../../examples/companion_radio/Features.h"
#include "../../examples/companion_radio/i18n/I18n.h"   // TRN: these labels are translated where they are shown
#include <cstdint>
#include <type_traits>
#include <stdio.h>
#include <time.h>
#include <helpers/ConfigSerializer.h>
#include <helpers/DynamicConfigSerializer.h>
#include <helpers/CommonGpsPrefs.h>
namespace packed {
#pragma pack(push, 1)
#include "../../examples/companion_radio/NodePrefs.h"
#pragma pack(pop)
}

extern const size_t NODE_PREFS_PACKED_SIZE;
const size_t NODE_PREFS_PACKED_SIZE = sizeof(packed::NodePrefsFields);
