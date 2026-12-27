#pragma once
// Screenshots over the companion protocol (ENABLE_SCREENSHOT).
// Not part of upstream MyMesh.cpp: included at its bottom, after all class
// definitions (as MyMeshBot.h and MyMeshCli.h).
//
// Frame format (11-byte header, little-endian multi-byte fields):
//   [0]    resp_code = RESP_CODE_SCREENSHOT
//   [1]    display_type (0=OLED page-based, 1=e-ink row-major MSB-first 1=white,
//                        2=RGB565 little-endian, row-major -- colour screens,
//                        3=RGB565 RLE (below), 4=Sharp row-major LSB-first 1=white,
//                        in the panel's own orientation, turned by `rotation`,
//                        5=RGB565, what changed since the last frame (ShotDelta.h),
//                        0xFF=nothing changed, no data)
//   [2]    rotation     (0-3, GxEPD2/Adafruit_GFX value; only meaningful for e-ink, Sharp)
//   [3..4] width  (uint16 LE — GxEPD2-reported visible width)
//   [5..6] height (uint16 LE — GxEPD2-reported visible height)
//   [7..8] chunk_idx    (uint16 LE)
//   [9..10] total_chunks (uint16 LE)
//   [11..] chunk data
//
// A frame goes out over loop() passes (shotPump), a chunk whenever the link
// has room for one (BaseSerialInterface::canWriteFrame()). Bluetooth queues
// only a few frames (the ESP32 4, sent one every 60 ms; the nRF52 12): a
// frame written whole at once had its writes refused there after the first
// few chunks, and the host never got a picture. USB takes them as they come.

#ifdef ENABLE_SCREENSHOT
#include "ShotDelta.h"
static const int SHOT_HDR = 11;
static const uint32_t SHOT_DATA = MAX_FRAME_SIZE - SHOT_HDR;

// A panel's own buffer (a mono screen), sent as it is: the chunks are cut
// from it as they go, so nothing is kept but where they're up to.
struct ShotBuf {
    BaseSerialInterface* ser;
    const uint8_t* buf;
    uint32_t size, off;
    uint16_t chunk, chunks, w, h;
    uint8_t type, rot;
    bool on;
    uint32_t hash;   // of the bytes sent so far
    int target;
};
static ShotBuf s_buf;
// The link that got the last frame whole: "nothing changed" and a delta are
// only for it, and when it says so. -2: none.
static const int SHOT_NOBODY = -2;
static int s_shot_of = SHOT_NOBODY;
static uint32_t shotHash(uint32_t h, const uint8_t* b, uint32_t n) {   // FNV-1a
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
static uint32_t shotHashSeed(uint8_t type, uint8_t rot) { return 2166136261u ^ type ^ (uint32_t)rot << 8; }
static const int SHOT_CHUNKS_PER_LOOP = 64;   // USB: a frame in a few passes

#if defined(DISPLAY_CLASS) && defined(UI_SCREENSHOT_RGB565)
// A colour UI's frame (RGB565, display type 2) goes out band by band, in the
// same frames a whole buffer would be cut into.
// Asked for RLE (type 3), each row is coded first: a byte c, then for c < 128
// that many + 1 pixels as they are, for c >= 128 one pixel that is there
// c - 127 times. A UI's flat colours shrink ~6x. Its size isn't known until
// the end, so the chunks say 0xFFFF for their count but the last, which says it.
// The RLE frames come from the panel's copy (UITask::shotMirror), rows coded
// as the link takes them (shotPump): the loop isn't held up, touch is read as
// ever (a row from a moment later than the one above it: a screen in motion
// may show a seam). Without that copy (no memory for it, or a plain RGB565
// frame asked for) the screen is drawn afresh and sent at once.
static const int SHOT_MAX_W = 480;
// A pass codes and sends as long as the rest of the loop took since the last
// one, within these: half the time each while the L2 draws (40 rows a pass,
// a dragged list's frame was six passes and 170 ms), the radio and touch are
// never held up long.
static const uint32_t SHOT_LOOP_MIN_US = 12000, SHOT_LOOP_MAX_US = 60000;
struct ShotTx {
    BaseSerialInterface* ser;
    int w, h, y;                 // y: the next row (shotPump)
    uint32_t total, done;
    uint16_t chunk, chunks;
    uint32_t fill;
    bool cut, rle, pumping;
    bool delta;                  // coded against `sent`
    const uint16_t* mirror;
    uint16_t* sent;              // the frame the host has once this one is out; null: it takes no deltas
    ShotDelta coder;
    int target;
    uint16_t qlen, qpos;         // the coded row in q, and how much of it is in chunks
    uint8_t q[ShotDelta::rowMax(SHOT_MAX_W)];
    uint8_t f[MAX_FRAME_SIZE];   // its own: other replies go out between rows
};
static ShotTx s_tx;
// The chunk filled so far, out; `last` gives the count (RLE).
static void shotOut(ShotTx& t, bool last) {
    uint8_t* o = t.f;
    const uint16_t n = t.rle ? (last ? t.chunk + 1 : 0xFFFF) : t.chunks;
    o[0] = RESP_CODE_SCREENSHOT;
    o[1] = t.delta ? SCREENSHOT_TYPE_RGB565_DELTA : t.rle ? SCREENSHOT_TYPE_RGB565_RLE : SCREENSHOT_TYPE_RGB565;
    o[2] = 0;
    o[3] = t.w & 0xFF; o[4] = t.w >> 8;
    o[5] = t.h & 0xFF; o[6] = t.h >> 8;
    o[7] = t.chunk & 0xFF; o[8] = t.chunk >> 8;
    o[9] = n & 0xFF; o[10] = n >> 8;
    if (t.ser->writeFrame(o, SHOT_HDR + t.fill) < SHOT_HDR + t.fill) { t.cut = true; return; }   // the host asks again
    t.chunk++;
    t.fill = 0;
}
// Bytes into the chunk, each full one out.
static void shotPut(ShotTx& t, const void* src, uint32_t left) {
    const uint8_t* b = (const uint8_t*)src;
    while (left && !t.cut) {
        const uint32_t k = min(left, SHOT_DATA - t.fill);
        memcpy(&t.f[SHOT_HDR + t.fill], b, k);
        t.fill += k; b += k; left -= k; t.done += k;
        if (t.fill == SHOT_DATA || (!t.rle && t.done == t.total)) shotOut(t, false);
    }
}
// One row of n pixels coded into q; its length.
static uint16_t shotRleRow(const uint16_t* px, int n, uint8_t* q) {
    uint16_t len = 0;
    for (int i = 0; i < n; ) {
        int r = 1;
        while (i + r < n && r < 128 && px[i + r] == px[i]) r++;
        if (r >= 2) {
            q[len++] = 127 + r;
            memcpy(&q[len], &px[i], 2); len += 2;
            i += r;
            continue;
        }
        int k = i + 1;   // pixels as they are, up to the next run
        while (k < n && k - i < 128 && !(k + 1 < n && px[k + 1] == px[k])) k++;
        q[len++] = k - i - 1;
        memcpy(&q[len], &px[i], (size_t)(k - i) * 2); len += (k - i) * 2;
        i = k;
    }
    return len;
}
// A band drawn afresh (captureBands), out as it comes.
static void shotBand(void* ctx, int y0, int rows, const uint16_t* px) {
    (void)y0;
    ShotTx& t = *(ShotTx*)ctx;
    if (t.cut) return;
    if (!t.total) {
        t.total = (uint32_t)t.w * t.h * 2;
        t.chunks = (uint16_t)((t.total + SHOT_DATA - 1) / SHOT_DATA);
    }
    if (!t.rle) { shotPut(t, px, (uint32_t)t.w * rows * 2); return; }
    for (int r = 0; r < rows && !t.cut; r++) shotPut(t, t.q, shotRleRow(px + r * t.w, t.w, t.q));
}
#endif

// Nothing new: the host's last frame still is the screen.
static void shotUnchanged(BaseSerialInterface* ser, uint8_t* o) {
    memset(o, 0, SHOT_HDR);
    o[0] = RESP_CODE_SCREENSHOT;
    o[1] = SCREENSHOT_UNCHANGED;
    o[9] = 1;   // one chunk, no data
    ser->writeFrame(o, SHOT_HDR);
}

void MyMesh::handleScreenshotRequest(bool rle, bool has_last, bool delta) {
    s_buf.on = false;   // a frame still going is dropped: this one is asked for
    has_last = has_last && s_shot_of == _serial->replyTarget();
    #ifdef DISPLAY_CLASS
    extern UITask ui_task;   // main.cpp -- the Listener may be the UI Core, not UITask
    #ifdef UI_SCREENSHOT_RGB565
    // The host has a frame and takes "unchanged": nothing new on the panel.
    ShotTx& t = s_tx;
    if (has_last && !ui_task.shotWorthIt()) {
        t.pumping = false;
        shotUnchanged(_serial, out_frame);
        return;
    }
    const bool sent_kept = t.sent != nullptr;   // the last frame went into shotSent()
    s_shot_of = SHOT_NOBODY;   // until this one is out
    memset(&t, 0, offsetof(ShotTx, q));
    t.ser = _serial;
    t.rle = rle;
    t.target = _serial->replyTarget();
    if (rle && (t.mirror = ui_task.shotMirror(t.w, t.h)) && t.w <= SHOT_MAX_W) {
        bool fresh = true;
        t.sent = delta ? ui_task.shotSent(fresh) : nullptr;
        t.delta = t.sent && !fresh && has_last && sent_kept;
        t.pumping = true;
        shotPump();   // the first rows now
        return;
    }
    if (rle && t.w > SHOT_MAX_W) t.rle = false;   // wider than a coded row holds: plain
    const bool ok = ui_task.captureBands(t.w, t.h, false, shotBand, &t);
    if (!ok) writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    else if (t.rle && !t.cut) shotOut(t, true);   // the rest, and the count
    if (ok && !t.cut) s_shot_of = t.target;
    #else
    if (!ui_task.hasDisplay()) {
        writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
        return;
    }

    DisplayDriver* display = ui_task.getDisplay();
    if (!display) {
        writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
        return;
    }

    const uint8_t* buffer = display->getBuffer();
    uint16_t bufferSize = display->getBufferSize();

    if (buffer && bufferSize > 0) {
        if (has_last && s_buf.buf == buffer && s_buf.size == bufferSize &&
            shotHash(shotHashSeed(display->getDisplayType(), display->screenshotRotation()), buffer, bufferSize) == s_buf.hash) {
            shotUnchanged(_serial, out_frame);
            return;
        }
        s_shot_of = SHOT_NOBODY;   // until this one is out
        sendScreenshotResponse(display->getDisplayType(), display->screenshotRotation(),
                               (uint16_t)display->screenshotWidth(), (uint16_t)display->screenshotHeight(),
                               buffer, bufferSize);
    } else {
        writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    }
    #endif
    #else
    writeErrFrame(ERR_CODE_UNSUPPORTED_CMD);
    #endif
    (void)rle; (void)has_last; (void)delta;
}

// A mono panel's buffer: out over the next passes (shotPump).
void MyMesh::sendScreenshotResponse(uint8_t displayType, uint8_t rotation, uint16_t width, uint16_t height,
                                    const uint8_t* buffer, uint32_t bufferSize) {
    ShotBuf& s = s_buf;
    s.ser = _serial;
    s.buf = buffer; s.size = bufferSize; s.off = 0;
    s.type = displayType; s.rot = rotation; s.w = width; s.h = height;
    s.chunk = 0;
    s.hash = shotHashSeed(displayType, rotation);
    s.target = _serial->replyTarget();
    s.chunks = (uint16_t)((bufferSize + SHOT_DATA - 1) / SHOT_DATA);
    s.on = true;
    shotPump();   // the first chunks now
}

bool MyMesh::shotPending() const {
#if defined(DISPLAY_CLASS) && defined(UI_SCREENSHOT_RGB565)
    if (s_tx.pumping) return true;
#endif
    return s_buf.on;
}

// From loop(): as much of the frame going out as the link takes now.
void MyMesh::shotPump() {
    ShotBuf& s = s_buf;
    for (int n = 0; s.on && n < SHOT_CHUNKS_PER_LOOP && s.ser->canWriteFrame(); n++) {
        uint8_t* o = out_frame;
        o[0] = RESP_CODE_SCREENSHOT;
        o[1] = s.type;
        o[2] = s.rot;
        o[3] = s.w & 0xFF; o[4] = s.w >> 8;
        o[5] = s.h & 0xFF; o[6] = s.h >> 8;
        o[7] = s.chunk & 0xFF; o[8] = s.chunk >> 8;
        o[9] = s.chunks & 0xFF; o[10] = s.chunks >> 8;
        const uint32_t k = min(SHOT_DATA, s.size - s.off);
        memcpy(&o[SHOT_HDR], s.buf + s.off, k);
        // A chunk the link refused (USB: the host not reading, the write timed
        // out) ends the frame -- the rest would each wait out the same
        // timeout; the host asks for the frame again.
        if (s.ser->writeFrame(o, SHOT_HDR + k) < SHOT_HDR + k) { s.on = false; break; }
        s.hash = shotHash(s.hash, &o[SHOT_HDR], k);
        s.off += k;
        if (++s.chunk >= s.chunks) { s.on = false; s_shot_of = s.target; }
    }
#if defined(DISPLAY_CLASS) && defined(UI_SCREENSHOT_RGB565)
    ShotTx& t = s_tx;
    static uint32_t left_at = 0;   // the last pass's end
    struct Leave { ~Leave() { left_at = micros(); } } leave;
    const uint32_t t0 = micros(), room = constrain(t0 - left_at, SHOT_LOOP_MIN_US, SHOT_LOOP_MAX_US);
    while (t.pumping) {
        // The coded row into chunks, each full one out while the link has room.
        while (t.qpos < t.qlen || t.fill == SHOT_DATA) {
            if (t.fill == SHOT_DATA) {
                if (!t.ser->canWriteFrame()) return;
                shotOut(t, false);
                if (t.cut) { t.pumping = false; return; }
                continue;
            }
            const uint32_t k = min((uint32_t)(t.qlen - t.qpos), SHOT_DATA - t.fill);
            memcpy(&t.f[SHOT_HDR + t.fill], t.q + t.qpos, k);
            t.fill += k; t.qpos += k;
        }
        if (t.y >= t.h) {   // the rest, and the count
            if (!t.ser->canWriteFrame()) return;
            shotOut(t, true);
            t.pumping = false;
            if (!t.cut) s_shot_of = t.target;
            return;
        }
        if (micros() - t0 > room) return;
        const uint16_t* px = t.mirror + t.y * t.w;
        uint16_t* was = t.sent ? t.sent + t.y * t.w : nullptr;
        if (t.delta) t.qlen = t.coder.row(px, was, t.w, t.q);
        else {
            t.qlen = shotRleRow(px, t.w, t.q);
            if (was) memcpy(was, px, (size_t)t.w * 2);
        }
        t.qpos = 0;
        t.y++;
    }
#endif
}
#endif // ENABLE_SCREENSHOT
