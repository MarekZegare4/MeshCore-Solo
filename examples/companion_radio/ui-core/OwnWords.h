#pragma once
// One's own words for WordSuggest.h, gathered anew when a field opens and kept
// nowhere else: what was sent before (the messages in memory), the names of
// the channels, of the favourites and of who there are messages with; the other
// contacts' come after. What is deleted from the history is not offered again.
//
// UI Core (docs/solo/developer/ui-core.md): no drawing.

#include "WordSuggest.h"
#include "MessageHistory.h"
#include "ContactControl.h"

namespace suggest {

static void gather(Own& out, const MessageHistory& h) {
  out.clear();
#if FEAT_KID_MODE
  const bool kid = the_mesh.kidModeActive();
  ChannelDetails kid_cd;
  const uint8_t kid_ch = kid ? the_mesh.kidAllowedChannel(&kid_cd) : NodePrefs::NO_CHANNEL;
  if (kid && kid_ch == NodePrefs::NO_CHANNEL) return;
#endif
  for (int j = 0; j < h.chHistCount(); j++) {
    const ChHistEntry& e = h.chAtPos(h.chHistPosNewest(j));
#if FEAT_KID_MODE
    if (kid && e.ch_idx != kid_ch) continue;
#endif
    const char* t = e.text;
    if (!strncmp(t, "Me: ", 4)) out.add(t + 4, true);   // UiCore::sendChannelText()
  }
#if FEAT_KID_MODE
  if (kid) {
    out.add(kid_cd.name, false);
    return;
  }
#endif
  uint8_t seen[4] = {};
  for (int j = 0; j < h.dmHistCount(); j++) {
    const DmHistEntry& e = h.dmAtPos(h.dmHistPosNewest(j));
    if (e.outgoing) out.add(e.text, true);
    ContactInfo c;
    if (memcmp(seen, e.prefix, 4) && MessageHistory::contactByPrefix(e.prefix, c)) out.add(c.name, false);
    memcpy(seen, e.prefix, 4);
  }
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails ch;
    if (the_mesh.getChannel(i, ch)) out.add(ch.name, false);
  }
  for (int i = 0, n = the_mesh.getNumContacts(); i < n; i++) {
    ContactInfo c;
    if (the_mesh.getContactByIdx(MAX_ANON_CONTACTS + i, c) && c.type == ADV_TYPE_CHAT) out.add(c.name, false, !contactctl::favourite(c));
  }
}

}  // namespace suggest
