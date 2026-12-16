#pragma once
// Language packs over the companion protocol: CMD_LANG, Solo's. Included at
// the bottom of MyMesh.cpp, as MyMeshRoutes.h. The pack and where it lies:
// i18n/LangPack.h; the client: the configurator (meshcore-solo-site).
//
// All values little-endian; a reply is RESP_CODE_LANG with the sub-command
// echoed, or RESP_CODE_OK / RESP_CODE_ERR.
//
//   0 INFO   -> [sub] [ver] [state] [max_size:4] [per_frame]
//               [id] [count:4] [size:4] [made_at:4] [code:8] [name...]
//               state 0: packs here; 1: a board without them (English only);
//               2: the firmware takes them but has nowhere to keep one (ESP32:
//               no "lang" partition yet, one USB update with the full image
//               brings it; nRF52: the QSPI flash did not start).
//               id 0: no pack on the device.
//   1 BEGIN  [size:4]            -> [sub]          (ESP32 erases the slot: ~1 s)
//   2 DATA   [offset:4] [bytes]  -> OK             (in order: offset = bytes so far)
//   3 END                        -> [sub] [id]     (checked whole, then shown)
//   4 DELETE                     -> OK             (English; ui_lang kept)
//   5 ABORT                      -> OK
//
// END and DELETE set the language and tell the UI (Listener::onLanguagePack):
// the configurator's "put Polish on" is Polish on the screen when it is done.

#include "i18n/LangPack.h"

#define RESP_CODE_LANG  0x7C

namespace lang_cmd {
  enum : uint8_t { INFO = 0, BEGIN = 1, DATA = 2, END = 3, DELETE = 4, ABORT = 5 };
  enum : uint8_t { HERE = 0, NO_PACKS = 1, NO_PARTITION = 2 };
  static const uint8_t PROTO_VER = 1;
  static const int     PER_FRAME = (MAX_FRAME_SIZE - 6) & ~3;
  inline uint32_t get32(const uint8_t* p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
  inline void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
}

void MyMesh::handleLangCommand(const uint8_t* frame, size_t len) {
  using namespace lang_cmd;
  if (len < 2) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
  const uint8_t sub = frame[1];
  int i = 0;

  if (sub == INFO) {
    out_frame[i++] = RESP_CODE_LANG;
    out_frame[i++] = INFO;
    out_frame[i++] = PROTO_VER;
#if I18N_PACKS
    i18n::pack::Packs& P = i18n::pack::packs();
    const i18n::Lang* L = P.active();
    out_frame[i++] = P.available() ? HERE : NO_PARTITION;
    put32(&out_frame[i], i18n::pack::SLOT_SIZE); i += 4;
    out_frame[i++] = PER_FRAME;
    out_frame[i++] = L ? L->id : 0;
    put32(&out_frame[i], L ? L->count : 0); i += 4;
    put32(&out_frame[i], P.activeSize()); i += 4;
    put32(&out_frame[i], P.activeStamp()); i += 4;
    memset(&out_frame[i], 0, 8);
    if (L) strncpy((char*)&out_frame[i], L->code, 7);
    i += 8;
    if (L) { size_t n = strlen(L->name); memcpy(&out_frame[i], L->name, n); i += n; }
#else
    out_frame[i++] = NO_PACKS;
    memset(&out_frame[i], 0, 4 + 1 + 1 + 4 + 4 + 4 + 8); i += 26;
#endif
    _serial->writeFrame(out_frame, i);
    return;
  }

#if I18N_PACKS
  i18n::pack::Packs& P = i18n::pack::packs();
  if (!P.available()) { writeErrFrame(ERR_CODE_UNSUPPORTED_CMD); return; }
  if (sub == BEGIN) {
    if (len < 6) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    const uint32_t size = get32(&frame[2]);
    const i18n::pack::Packs::Result r = P.beginUpload(size);
#if I18N_PACK_FILES
    // A file on the bulk filesystem (StorageMap.h), beside the one in use:
    // only with room for it, the contacts' and settings' most held for them.
    // beginUpload() dropped the pack two back, so the room is counted again.
    _store->bulkFreed(_store->getBulkFS());
    if (r == i18n::pack::Packs::OK) {
      FILESYSTEM* fs = _store->getBulkFS();
      if (_store->bulkRoom(fs) < size + 4 * _store->blockSize(fs)) { P.abort(); writeErrFrame(ERR_CODE_TABLE_FULL); return; }
      _store->bulkSpent(fs, size + _store->blockSize(fs));
    }
#endif
    if (r == i18n::pack::Packs::TOO_BIG) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    if (r != i18n::pack::Packs::OK) { writeErrFrame(ERR_CODE_FILE_IO_ERROR); return; }
    out_frame[i++] = RESP_CODE_LANG;
    out_frame[i++] = BEGIN;
    _serial->writeFrame(out_frame, i);

  } else if (sub == DATA) {
    if (!P.uploading()) { writeErrFrame(ERR_CODE_BAD_STATE); return; }
    if (len < 6) { P.abort(); writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    const i18n::pack::Packs::Result r = P.data(get32(&frame[2]), &frame[6], (uint32_t)(len - 6));
    if (r == i18n::pack::Packs::OUT_OF_ORDER) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }
    if (r != i18n::pack::Packs::OK) { writeErrFrame(ERR_CODE_FILE_IO_ERROR); return; }
    writeOKFrame();

  } else if (sub == END) {
    if (!P.uploading()) { writeErrFrame(ERR_CODE_BAD_STATE); return; }
    if (P.end() != i18n::pack::Packs::OK) { writeErrFrame(ERR_CODE_ILLEGAL_ARG); return; }   // not a sound pack
    _prefs.ui_lang = P.active()->id;
    savePrefs();
    if (_listener) _listener->onLanguagePack();
    out_frame[i++] = RESP_CODE_LANG;
    out_frame[i++] = END;
    out_frame[i++] = _prefs.ui_lang;
    _serial->writeFrame(out_frame, i);

  } else if (sub == DELETE) {
    if (!P.remove()) { writeErrFrame(ERR_CODE_NOT_FOUND); return; }
    if (_listener) _listener->onLanguagePack();
    writeOKFrame();

  } else if (sub == ABORT) {
    P.abort();
    writeOKFrame();

  } else {
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
  }
#if I18N_PACK_FILES
  // Ended, dropped or a pack deleted: files went, counted again. (An error's
  // return above skips this: the count is then short, which only means it's
  // counted again sooner.)
  if (sub != BEGIN && !P.uploading()) _store->bulkFreed(_store->getBulkFS());
#endif
#else
  writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
#endif
}
