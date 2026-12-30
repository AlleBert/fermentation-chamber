// ESP32 transport for the update state machine: HTTPS out, inactive slot in.
//
// Compiled only on the device. Nothing here is a decision: it moves bytes and
// reports what happened. Every accept/refuse lives in
// FirmwareUpdateManager.cpp, where the host suite can drive it.
//
// The connection is outbound only. No listen socket exists on the device, which
// is why the LAN stays the only place the web UI is reachable from while a phone
// on 4G can still command the chamber through the broker.
//
// WHY THIS FILE DOES NOT USE THE ARDUINO "Update" CLASS OR esp_ota_write
// ----------------------------------------------------------------------
// Measured on the chamber (2026-12-28/29), with the board's own numbers:
//
//   boot, no TLS yet      free ~100 KB   maxblock 57-59 KB   handshake fits
//   one TLS session open  free  ~54 KB   maxblock 38.9 KB    malloc(4096) == NULL
//   session closed        free  ~99 KB   maxblock 40-51 KB   handshake barely fits
//   4 KB reserved first   free  ~94 KB   maxblock 53 KB      handshake FAILS
//
// So the Updater's 4096-byte page buffer cannot be allocated after a handshake, and
// reserving it before one starves the handshake. The two do not coexist in this
// DRAM. Writing whole sectors through esp_partition_write needs no buffer at all
// (one sector is staged in .bss), which is why the slot is filled that way here.
//
// WHY ONE SESSION AND ONE CHUNK PER BOOT
// --------------------------------------
// A TLS handshake is affordable exactly once per boot on this board, and the
// network holds ~10-13 s of sustained traffic before BEACON_TIMEOUT. A 1.3 MB image
// needs ~45 s. So a session carries a bounded chunk (UPDATE_CHUNK_BYTES) and the
// rest continues from the next boot at a sector-aligned journal offset. The digest
// is therefore computed by reading the slot back at the end - no single boot ever
// sees all the bytes, and reading back also proves the writes landed.

#ifdef ARDUINO_ARCH_ESP32

#include "FirmwareUpdateManager.h"
#include "MqttManager.h"

// See MqttManager::suspendTls(): one TLS session at a time here.
extern MqttManager mqtt;
#include "Config.h"
#include "FirmwareUpdateTransport.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

// Defined in MqttManager.cpp: the update host gets its own single-anchor bundle,
// because parsing two anchors was measured to push the handshake over the memory
// cliff on this board (X509 failure at maxblock 47092 while the broker connected).
extern const char *update_ca;

class EspUpdateTransport : public UpdateTransport {
public:
  // The manifest is 500 bytes and a failure here is instant (http.begin succeeds,
  // GET returns -1 because the freshly associated station cannot route yet - measured
  // at 6-7 s after boot, while the broker in the same firmware connects at ~11 s).
  // Retrying costs no TLS memory precisely BECAUSE nothing was allocated, and it is
  // the difference between "the update needs six reboots to fetch a manifest" and one.
  bool fetchManifest(char *buf, size_t cap, size_t &len) override {
    for (int tryNo = 1; tryNo <= 3; ++tryNo) {
      if (fetchManifestOnce(buf, cap, len))
        return true;
      DEBUG_PRINTF("[UPD] manifest attempt %d failed\n", tryNo);
      closeStream();
      if (tryNo == 3)
        break;
      // A failed TLS attempt on this core leaves the heap fragmented ASYNCHRONOUSLY:
      // ESP.getMaxAllocHeap() here still reports the pre-handshake 55 KB while the
      // ~47 KB the next verify needs is already gone. The broker's own last failure is
      // the truthful number. If it fell below the verify floor, retrying this boot is
      // self-deception - the reboot that follows is the only thing that restores the
      // block (measured: 55284 -> BEACON kills the handshake -> retries at a real
      // 40948 all fail BIGNUM).
      delay(4000); // let the async TLS teardown actually finish
      const uint32_t block =
          mqtt.lastTlsAttemptMaxBlock() != 0 &&
                  mqtt.lastTlsAttemptMaxBlock() < ESP.getMaxAllocHeap()
              ? mqtt.lastTlsAttemptMaxBlock()
              : ESP.getMaxAllocHeap();
      if (block < MQTT_REBOOT_MIN_MAXBLOCK) {
        DEBUG_PRINTF("[UPD] maxblock %lu below the verify floor - reboot, not retry, "
                     "restores it\n", (unsigned long)block);
        return false;
      }
    }
    return false;
  }

  bool fetchManifestOnce(char *buf, size_t cap, size_t &len) {
    if (!open(urlManifest(), true))
      return false;

    // begin() returning false and GET() returning -1 both end up as "manifest fetch
    // failed", and they are completely different worlds (URL/HTTPClient setup versus a
    // socket or TLS problem). Twelve instant failures on a board with 55 KB of
    // contiguous heap proved the difference matters.
    const bool began = _http.begin(*_client, _url);
    DEBUG_PRINTF("[UPD] http.begin=%d url=%.90s client=%p\n", (int)began,
                 _url.c_str(), (void *)_client);
    if (!began) {
      closeStream();
      return false;
    }
    _http.setReuse(true); // ONE session carries the manifest AND the image chunk
    _http.setTimeout(15000);
    _http.setConnectTimeout(10000);
    const int code = getFollowingRedirects(_http);
    if (code != HTTP_CODE_OK) {
      // Without this line the only trace is "manifest fetch failed": an HTTP
      // status (302 means redirect-following died, 404 means the asset name is
      // wrong) and a negative HTTPClient error (-1 connection, -4 TLS) are
      // different worlds, and on a board behind 4G this is the only witness.
      DEBUG_PRINTF("[UPD] manifest GET=%d\n", code);
      closeStream();
      return false;
    }
    const int available = _http.getSize();
    if (available < 0 || (size_t)available + 1 > cap) {
      closeStream();
      return false; // unknown length or too large for the caller's buffer
    }
    WiFiClient *stream = _http.getStreamPtr();
    size_t got = 0;
    const unsigned long started = millis();
    while (got < (size_t)available && _http.connected() &&
           millis() - started < 30000) {
      const size_t space = (size_t)available - got;
      const int n = stream->readBytes(buf + got, space > 512 ? 512 : space);
      if (n <= 0)
        break;
      got += (size_t)n;
    }
    if (got != (size_t)available) {
      closeStream();
      return false;
    }
    buf[got] = '\0';
    len = got;
    // The session stays OPEN on purpose: a second handshake does not fit in what
    // the first one leaves behind (measured twice), and the body was read to its
    // exact Content-Length so the socket is clean for the next request.
    DEBUG_PRINTLN("[UPD] manifest read; session kept open for the chunk");
    return true;
  }

  // Locates the inactive slot. Allocation-free by the reasoning at the top of this
  // file: nothing here may need a heap block while a TLS session is alive.
  bool beginAttempt() override {
    const esp_partition_t *running = esp_ota_get_running_partition();
    _part = esp_ota_get_next_update_partition(running);
    if (_part == nullptr || (running != nullptr && _part == running)) {
      // With otadata empty (erased by hand during bring-up) the "next" partition
      // came back as the running one, and writing the image you are executing is
      // not an A/B update any more: a power cut leaves no bootable slot.
      DEBUG_PRINTF("[UPD] no safe inactive slot (running=%s)\n",
                   running != nullptr ? running->label : "?");
      _part = nullptr;
      return false;
    }
    DEBUG_PRINTF("[UPD] slot %s @0x%x heap=%u maxblock=%u\n", _part->label,
                 (unsigned)_part->address, (unsigned)ESP.getFreeHeap(),
                 (unsigned)ESP.getMaxAllocHeap());
    return true;
  }

  // Requests `fromOffset .. min(size, fromOffset + UPDATE_CHUNK_BYTES)`. Called on
  // the connection fetchManifest already established, so no second handshake.
  bool openImage(const ReleaseManifest &m, uint32_t fromOffset) override {
    _declared = m.size;
    _resumeFrom = fromOffset;
    if (!open(m.url, true))
      return false;

    const uint32_t budget = UPDATE_CHUNK_BYTES == 0
                                ? m.size
                                : (fromOffset + UPDATE_CHUNK_BYTES > m.size
                                       ? m.size - fromOffset
                                       : UPDATE_CHUNK_BYTES);
    const uint32_t last = fromOffset + budget;
    char range[64];
    snprintf(range, sizeof(range), "bytes=%lu-%lu", (unsigned long)fromOffset,
             (unsigned long)(last > 0 ? last - 1 : 0));

    const bool reused = _client != nullptr && _client->connected();
    DEBUG_PRINTF("[UPD] chunk: from=%lu len=%lu reused=%d heap=%u maxblock=%u\n",
                 (unsigned long)fromOffset, (unsigned long)budget, (int)reused,
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

    _http.begin(*_client, _url);
    _http.setReuse(true);
    _http.addHeader("Range", range);
    _http.setTimeout(20000);
    _http.setConnectTimeout(10000);
    const int code = getFollowingRedirects(_http);
    _openStatus = code;
    if (code != HTTP_CODE_OK && code != HTTP_CODE_PARTIAL_CONTENT) {
      DEBUG_PRINTF("[UPD] image GET=%d\n", code);
      closeStream();
      return false;
    }
    const int contentLen = _http.getSize();
    if (code == HTTP_CODE_PARTIAL_CONTENT) {
      // The server honoured the Range: the stream is exactly the requested window.
      _sessionEnd = fromOffset + (contentLen > 0 ? (uint32_t)contentLen : budget);
      if (_sessionEnd > m.size)
        _sessionEnd = m.size;
    } else if (fromOffset == 0) {
      _sessionEnd = contentLen > 0 ? (uint32_t)contentLen : m.size;
    } else {
      // 200 on a resumed request means the host ignored Range. The bytes would come
      // from the start while the slot is positioned further along: writing that
      // would silently produce an image that is neither the old prefix nor the new
      // release. Refuse instead of corrupting the slot.
      DEBUG_PRINTLN("[UPD] host ignored Range; refusing to splice the image");
      closeStream();
      return false;
    }
    _stream = _http.getStreamPtr();
    DEBUG_PRINTF("[UPD] chunk stream open: end=%lu heap=%u maxblock=%u\n",
                 (unsigned long)_sessionEnd, (unsigned)ESP.getFreeHeap(),
                 (unsigned)ESP.getMaxAllocHeap());
    return _stream != nullptr;
  }

  bool beginImage(uint32_t size) override {
    if (_part == nullptr)
      return false;
    if (_sessionEnd > size)
      _sessionEnd = size;
    _declared = size;
    _accepted = _resumeFrom;
    _wp = _resumeFrom;
    _pageLen = 0;
    _erasedBase = 0xFFFFFFFFu;
    if ((_wp & 4095u) != 0u) {
      // Everything this file writes is sector aligned; a misaligned resume would
      // rewrite bytes a previous boot already committed and hashed.
      DEBUG_PRINTLN("[UPD] resume offset not sector aligned");
      return false;
    }
    _overLength = false;
    _openStatus = -1;
    _started = millis();
    _lastWitness = _wp;
    _open = true;
    return true;
  }

  int readChunk(uint8_t *out, size_t cap) override {
    if (!_stream)
      return -1; // openImage() never succeeded
    if (_accepted >= _sessionEnd)
      return -1; // this boot's window is spent
    const size_t space = _sessionEnd - _accepted;
    const size_t want = cap < space ? cap : space;
    // The manager pumps this loop synchronously: even a chunk is far more than the
    // 30 s hardware watchdog budget, so every byte pulled also feeds the dog.
#if ENABLE_TASK_WATCHDOG
    esp_task_wdt_reset();
#endif
    // Kept deliberately: yielding lets the WiFi/lwIP task run between chunks. The
    // transfers that got furthest (1 182 896 of 1 296 256 bytes) had it in place.
    yield();
    const int pending = _stream->available();
    if (pending <= 0) {
      if (!_http.connected()) {
        DEBUG_PRINTF("[UPD] link closed at %lu/%lu bytes (%lu ms)\n",
                     (unsigned long)_accepted, (unsigned long)_declared,
                     (unsigned long)(millis() - _started));
        return -1;
      }
      // An empty read has to MEAN a period without data: returning instantly lets
      // the manager's stall budget burn in milliseconds and calls a merely-slow link
      // a dead one. 100 ms each turns 120 of them into ~12 s of real silence.
      delay(100);
      return 0;
    }
    const size_t ask = (size_t)pending < want ? (size_t)pending : want;
    const int n = _stream->readBytes(out, ask);
    if (n <= 0) {
      if (!_http.connected()) {
        DEBUG_PRINTF("[UPD] link closed at %lu/%lu bytes\n",
                     (unsigned long)_accepted, (unsigned long)_declared);
        return -1;
      }
      return 0;
    }
    if (_accepted - _lastWitness >= 131072) {
      _lastWitness = _accepted;
      const unsigned long ms = millis() - _started;
      DEBUG_PRINTF("[UPD] %lu/%lu bytes, %lu kB/s, heap=%u\n",
                   (unsigned long)_accepted, (unsigned long)_declared,
                   ms ? (unsigned long)(_accepted / (ms / 1000 ? ms / 1000 : 1)) / 1024
                      : 0,
                   (unsigned)ESP.getFreeHeap());
    }
    return n;
  }

  bool writeChunk(const uint8_t *buf, size_t len) override {
    if (!_open || !_part)
      return false;
    if (_accepted + len > _sessionEnd) {
      DEBUG_PRINTLN("[UPD] peer served more than the chunk asked for");
      _overLength = true;
      return false;
    }
    size_t i = 0;
    while (i < len) {
      const size_t take = (size_t)(1024 - _pageLen) < (len - i) ? (size_t)(1024 - _pageLen)
                                                               : (len - i);
      if (take == 0) {
        // _pageLen > 1024 means a staging bug, not a network condition: stop
        // everything rather than pump uncommitted bytes into the slot forever.
        DEBUG_PRINTLN("[UPD] staging invariant broken");
        return false;
      }
      memcpy(_page + _pageLen, buf + i, take);
      _pageLen += take;
      i += take;
      if (_pageLen == 1024 && !commitPage())
        return false;
    }
    _accepted += (uint32_t)len;
    return true;
  }

  // The last sector BOUNDARY fully written: bytes written beyond it sit inside a
  // sector a resumed boot will erase and rewrite anyway, so reporting them would
  // be a lie about what is durable.
  uint32_t committedOffset() const override { return _wp & ~4095u; }

  bool overLength() const override { return _overLength; }
  int openStatus() const override { return _openStatus; }
  uint32_t bytesWritten() const override { return _accepted; }

  // Network down, slot position kept: this is how a chunk ends on purpose.
  void closeStream() override {
    _stream = nullptr;
    _http.end();
    if (_client != nullptr) {
      _client->stop();
      delete _client;
      _client = nullptr;
    }
    mqtt.resumeTls(); // between boots the broker is allowed its heap back
  }

  bool endImage() override {
    if (!_open || !_part)
      return false;
    _open = false;
    closeStream(); // the read-back below must not compete with a live TLS session

    if (_pageLen > 0) {
      // Pad to a 4-byte program unit with 0xFF (erased flash). The padding sits
      // beyond _declared, so it is outside the hash and cannot lengthen the image.
      const size_t pad = (4u - (_pageLen & 3u)) & 3u;
      memset(_page + _pageLen, 0xFF, pad);
      _pageLen += pad;
      if (!commitPage())
        return false;
    }
    if (_wp < _declared) {
      DEBUG_PRINTF("[UPD] slot short: %lu of %lu\n", (unsigned long)_wp,
                   (unsigned long)_declared);
      return false;
    }

    // SHA-256 of what is actually in the slot. With a download resumed across
    // boots there is no single boot holding a complete accumulator, and reading back
    // additionally proves the writes landed. 1 KB buffer on purpose: a malloc fails
    // here and a bigger static buffer steals contiguity from the broker handshake
    // that follows.
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts_ret(&sha, 0) == 0;
    uint32_t left = _declared;
    uint32_t at = 0;
    while (ok && left > 0) {
      const size_t want = left < sizeof(_page) ? (size_t)left : sizeof(_page);
      if (esp_partition_read(_part, at, _page, want) != ESP_OK) {
        ok = false;
        break;
      }
      ok = mbedtls_sha256_update_ret(&sha, _page, want) == 0;
      at += (uint32_t)want;
      left -= (uint32_t)want;
#if ENABLE_TASK_WATCHDOG
      esp_task_wdt_reset();
#endif
    }
    uint8_t digest[32] = {0};
    if (ok)
      ok = mbedtls_sha256_finish_ret(&sha, digest) == 0;
    mbedtls_sha256_free(&sha);
    if (!ok) {
      DEBUG_PRINTLN("[UPD] read-back hash failed");
      return false;
    }
    static const char kHex[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
      _digestHex[i * 2] = kHex[digest[i] >> 4];
      _digestHex[i * 2 + 1] = kHex[digest[i] & 0x0F];
    }
    _digestHex[64] = '\0';
    _ended = true;
    DEBUG_PRINTF("[UPD] slot filled and hashed: %lu bytes, heap=%u\n",
                 (unsigned long)_declared, (unsigned)ESP.getFreeHeap());
    return true;
  }

  bool imageDigestHex(char *out, size_t cap) override {
    if (!_ended || cap < 65)
      return false;
    memcpy(out, _digestHex, 65);
    return true;
  }

  // Only ever reached for an image whose flash contents hashed to what the signed
  // manifest promised. esp_ota_set_boot_partition validates the image header too, so
  // a slot holding anything that is not a loadable app stays unbootable.
  bool markBootable() override {
    if (!_ended || _part == nullptr)
      return false;
    if (esp_ota_set_boot_partition(_part) != ESP_OK) {
      DEBUG_PRINTLN("[UPD] boot partition not switched");
      return false;
    }
    DEBUG_PRINTLN("[UPD] boot partition set to the staged slot");
    return true;
  }

  // Abandoning needs no flash undo: the slot only becomes bootable in
  // markBootable(), after the byte count and the read-back digest both matched.
  void abortImage() override {
    _open = false;
    _pageLen = 0;
    closeStream();
  }

  void setUrls(const char *manifestUrl, const char *imageUrl) override {
    _manifestUrl = manifestUrl ? manifestUrl : "";
    _imageUrl = imageUrl ? imageUrl : "";
  }

public:
  String urlManifest() const { return _manifestUrl.c_str(); }

private:
  // Erase immediately before each write, so resuming a sector a previous boot
  // already wrote is a rewrite rather than a mix of two images: the property that
  // makes a chunked download safe to interrupt anywhere.
  // Erase the whole 4 KB sector the first time a byte lands in it, then write pages
  // into it. Resuming therefore always re-erases and rewrites a partially written
  // sector, which is what makes an interrupted chunk safe: no sector can ever hold a
  // mix of two images.
  bool eraseFor(uint32_t at) {
    const uint32_t base = at & ~4095u;
    if (_erasedBase == base)
      return true;
    const esp_err_t err = esp_partition_erase_range(_part, base, 4096);
    if (err != ESP_OK) {
      // Every number that could explain WHICH offset this really is, plus the error
      // name: "erase failed at <n>" alone let a wrong _wp masquerade as flash damage.
      DEBUG_PRINTF("[UPD] erase failed at %lu: %s (part=%s size=%lu resume=%lu wp=%lu "
                   "acc=%lu end=%lu erased=%lu)\n",
                   (unsigned long)base, esp_err_to_name(err),
                   _part ? _part->label : "?", _part ? (unsigned long)_part->size : 0,
                   (unsigned long)_resumeFrom, (unsigned long)_wp,
                   (unsigned long)_accepted, (unsigned long)_sessionEnd,
                   (unsigned long)_erasedBase);
      return false;
    }
    _erasedBase = base;
    return true;
  }

  bool commitPage() {
    if (!eraseFor(_wp))
      return false;
    if (esp_partition_write(_part, _wp, _page, 1024) != ESP_OK) {
      DEBUG_PRINTF("[UPD] write failed at %lu\n", (unsigned long)_wp);
      return false;
    }
    _wp += 1024;
    // Reset the staging counter. Its absence here was the bug that cost a whole
    // evening: writeChunk computes take = 1024 - _pageLen, so with _pageLen pinned
    // at 1024 it re-committed the SAME page forever - _accepted stayed at 1024 while
    // _wp marched 1536 sectors to the end of the slot and died in
    // ESP_ERR_INVALID_SIZE. The host suite could never see it: FakeTransport models
    // the interface, not this file. If it breaks again the invariant assert below
    // fails the write instead of rewriting flash for 20 seconds.
    _pageLen = 0;
#if ENABLE_TASK_WATCHDOG
    esp_task_wdt_reset();
#endif
    return true;
  }

  // arduino core 2.x HTTPClient returns 3xx un-followed when it was given an
  // external client by reference. Follow explicitly, TLS only, and force a real
  // reconnect per hop: with a by-reference client http.end() leaves the socket
  // open, which would otherwise send hop N+1's request down hop N's connection.
  int getFollowingRedirects(HTTPClient &http) {
    const char *locations[] = {"Location"};
    int code = 0;
    for (int hop = 0; hop <= 4; ++hop) {
      http.collectHeaders(locations, 1);
      code = http.GET();
      if (code == HTTP_CODE_OK || code == HTTP_CODE_PARTIAL_CONTENT || code < 0)
        return code;
      if (code != 301 && code != 302 && code != 303 && code != 307 &&
          code != 308)
        return code;
      const String loc = http.header("Location");
      http.end();
      if (_client != nullptr)
        _client->stop();
      if (!loc.startsWith("https://")) {
        DEBUG_PRINTLN("[UPD] redirect refused: not https");
        return code; // plain http is not an update path
      }
      DEBUG_PRINTF("[UPD] hop %d -> %.60s\n", hop, loc.c_str());
      _url = loc;
      http.begin(*_client, _url);
      http.setTimeout(15000);
      http.setConnectTimeout(10000);
    }
    return code; // too many hops: surface the last status
  }

  bool open(const String &url, bool secure) {
    if (!secure)
      return false; // plain HTTP is not an update path
    mqtt.suspendTls();
    // maxblock, not just heap: an X509 failure with 90 KB free is a chain problem;
    // the same error at 30 KB of largest free block is an allocator problem. Opposite
    // fixes, and this is the only place the distinction is ever visible.
    DEBUG_PRINTF("[UPD] open heap=%u maxblock=%u url=%.60s\n",
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                 url.c_str());
    if (_client == nullptr) {
      _client = new WiFiClientSecure();
      _client->setCACert(update_ca);
    }
    _url = url;
    return true;
  }

  String _url;
  std::string _manifestUrl;
  std::string _imageUrl;
  WiFiClientSecure *_client = nullptr;
  HTTPClient _http;
  WiFiClient *_stream = nullptr;

  uint32_t _declared = 0;   // the release's total length
  uint32_t _sessionEnd = 0; // where this boot's chunk stops
  uint32_t _accepted = 0;   // bytes taken from the network
  uint32_t _resumeFrom = 0;
  bool _overLength = false;
  int _openStatus = -1;
  unsigned long _started = 0;
  uint32_t _lastWitness = 0;
  bool _open = false;

  const esp_partition_t *_part = nullptr;
  // ONE flash page (1024 B) staged in .bss, and the same buffer reused for the
  // read-back hash. Not smaller and not bigger, for two measured reasons: a flash
  // program write must be a multiple of 4 bytes, and the board's TLS handshake
  // needs every KB of contiguity it can get - the first build of this design carried
  // a 4096-byte sector buffer plus a 1024-byte read buffer and the broker handshake
  // then began failing X509 at boot on the same network that had worked hours
  // earlier. Sectors are still erased whole (see eraseFor()); only the staging
  // granularity changed.
  uint8_t _page[1024];
  size_t _pageLen = 0;
  uint32_t _wp = 0;            // next write position in the slot
  uint32_t _erasedBase = 0xFFFFFFFFu; // the 4 KB sector currently erased
  char _digestHex[65] = {0};
  bool _ended = false;
};

UpdateTransport *createUpdateTransport(const char *manifestUrl) {
  static EspUpdateTransport transport;
  transport.setUrls(manifestUrl ? manifestUrl : "", "");
  return &transport;
}

#endif // ARDUINO_ARCH_ESP32
