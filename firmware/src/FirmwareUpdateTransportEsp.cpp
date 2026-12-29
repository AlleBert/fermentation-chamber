// ESP32 transport for the update state machine: HTTPS out, inactive slot in.
//
// Compiled only on the device. Nothing here is a decision: it moves bytes and
// reports what happened. Every accept/refuse lives in
// FirmwareUpdateManager.cpp, where the host suite can drive it.
//
// The connection is outbound only. No listen socket exists on the device, which
// is why the LAN stays the only place the web UI is reachable from while a phone
// on 4G can still command the chamber through the broker.

#ifdef ARDUINO_ARCH_ESP32

#include "FirmwareUpdateManager.h"
#include "MqttManager.h"

// See MqttManager::suspendTls(): one TLS session at a time here.
extern MqttManager mqtt;
#include "Config.h"
#include "FirmwareUpdateTransport.h"
#include <esp_task_wdt.h>

#include <HTTPClient.h>
#include <esp_ota_ops.h>
#include "mbedtls/sha256.h"
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>

// Defined in MqttManager.cpp: one trust anchor list, not two that can drift.
extern const char *root_ca;

class EspUpdateTransport : public UpdateTransport {
public:
  bool fetchManifest(char *buf, size_t cap, size_t &len) override {
    if (!open(urlManifest(), true))
      return false;

    _http.begin(*_client, _url);
    _http.setReuse(true); // ONE session carries the manifest AND the image
    _http.setTimeout(15000);
    _http.setConnectTimeout(10000);
    const int code = getFollowingRedirects(_http);
    if (code != HTTP_CODE_OK) {
      // Without this line the only trace is "manifest fetch failed": an HTTP
      // status (302 means redirect-following died, 404 means the asset name is
      // wrong) and a negative HTTPClient error (-1 connection, -4 TLS) are
      // different worlds, and on a board behind 4G this is the only witness.
      DEBUG_PRINTF("[UPD] manifest GET=%d\n", code);
      endSession();
      return false;
    }
    const int available = _http.getSize();
    if (available < 0 || (size_t)available + 1 > cap) {
      release();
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
      release();
      return false;
    }
    buf[got] = '\0';
    len = got;
    // The session stays OPEN on purpose. This board pays for one TLS handshake
    // per boot: after the first one the largest free block is 40948 and a second
    // handshake fails (measured twice, 2026-12-27), while reusing the verified
    // session streamed the whole 1.3 MB image without a new handshake. The body
    // was read to its exact Content-Length, so the socket is clean for the next
    // request.
    DEBUG_PRINTLN("[UPD] manifest read; session kept open for the image");
    return true;
  }

  bool openImage(const ReleaseManifest &m) override {
    return openImageStream(m.url);
  }

  // Opens the inactive slot for writing.
  //
  // This used to be Update.begin(), which mallocs a 4096-byte page buffer. That
  // buffer cannot be had on this board once a TLS session exists (measured:
  // malloc(4096) == NULL, malloc(2048) fine, "largest free block" reported as
  // 38.9 KB), and reserving it before the handshake starves the handshake
  // instead: maxblock 59380 without it and 53236 with it, and the handshake needs
  // the 59 KB. The two allocations genuinely do not coexist in 320 KB of DRAM.
  //
  // So the arduino Updater class is out. esp_ota_* keeps only a SHA context and a
  // small struct (a few hundred bytes), and the streaming digest below is computed
  // into a member that lives in .bss, so nothing here has to win an allocation
  // race against the TLS session.
  bool beginAttempt() override {
    if (_otaOpen)
      return true;
    // Ask for the slot AFTER the one we are running, never "the next one" from
    // the partition table head. With otadata empty (it was erased by hand here
    // during bring-up) esp_ota_get_next_update_partition(NULL) returned ota_0 -
    // the partition the device was booting from - and esp_ota_begin accepted it.
    // An update that overwrites the running image is not an A/B update any more:
    // a power cut halfway through leaves no bootable slot at all, on a device
    // nobody can reach without a screwdriver. Refuse instead.
    const esp_partition_t *running = esp_ota_get_running_partition();
    _part = esp_ota_get_next_update_partition(running);
    if (_part == nullptr || (running != nullptr && _part == running)) {
      DEBUG_PRINTF("[UPD] no safe inactive slot (running=%s)\n",
                   running != nullptr ? running->label : "?");
      _part = nullptr;
      return false;
    }
    const esp_err_t err = esp_ota_begin(_part, OTA_SIZE_UNKNOWN, &_ota);
    if (err != ESP_OK) {
      DEBUG_PRINTF("[UPD] esp_ota_begin failed: %s\n", esp_err_to_name(err));
      return false;
    }
    _otaOpen = true;
    _tailLen = 0;
    DEBUG_PRINTF("[UPD] slot opened: %s @0x%x heap=%u maxblock=%u\n",
                 _part->label, (unsigned)_part->address,
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    return true;
  }

  bool beginImage(uint32_t size) override {
    _declared = size;
    _written = 0;
    _started = millis();
    _lastWitness = 0;
    if (!_otaOpen && !beginAttempt())
      return false;
    mbedtls_sha256_init(&_sha);
    _shaInit = mbedtls_sha256_starts_ret(&_sha, 0) == 0;
    if (!_shaInit) {
      DEBUG_PRINTLN("[UPD] sha256 init failed - refusing to write");
      return false;
    }
    _open = true;
    return true;
  }


  int readChunk(uint8_t *out, size_t cap) override {
    if (!_stream)
      return -1; // openImage() never succeeded
    if (_written >= _declared)
      return -1;
    const size_t space = _declared - _written;
    if (space == 0)
      return -1; // the caller asked past the promise
    const size_t want = cap < space ? cap : space;
    // The manager pumps this loop synchronously: 1.3 MB over TLS is far more
    // than the 30 s hardware watchdog budget, so every byte pulled also feeds
    // the dog. Without this the download ends in a WDT reset mid-write.
#if ENABLE_TASK_WATCHDOG
    esp_task_wdt_reset();
#endif
    // Kept deliberately, after being removed on a throughput theory and reverted:
    // yielding lets the WiFi/lwIP task run between chunks, and the transfers that
    // got furthest (1 182 896 of 1 296 256 bytes) had it in place. Dropping it
    // bought no measurable rate and coincided with the association dying earlier.
    // Read what has already been decrypted instead of blocking until a full 1024
    // bytes arrive: a TLS record boundary can leave fewer bytes pending, and the
    // blocking form spent its whole timeout waiting for data that had already been
    // counted, which is how a stalled link looks identical to a slow one.
    yield();
    const int pending = _stream->available();
    if (pending <= 0) {
      if (!_http.connected()) {
        DEBUG_PRINTF("[UPD] link closed at %u/%u bytes (%lu ms)\n",
                     (unsigned)_written, (unsigned)_declared,
                     (unsigned long)(millis() - _started));
        return -1;
      }
      // An empty read has to MEAN a period without data. Returning instantly
      // would let the manager's kMaxEmptyReads budget burn in milliseconds and
      // report "download stalled" on a connection that was merely between TLS
      // records - which is exactly what this did once, at 1295648 bytes with the
      // link healthy. 100 ms per empty read gives 120 of them ~12 s of real
      // silence, and the watchdog is fed on every call either way.
      delay(100);
      return 0;
    }
    const size_t ask = (size_t)pending < want ? (size_t)pending : want;
    const int n = _stream->readBytes(out, ask);
    if (n <= 0) {
      // readBytes returning 0 is ambiguous: a slow server or a dead session. A
      // dropped TLS session must be reported as -1 now, because the manager would
      // otherwise spend 120 empty reads (~2 minutes) before saying "stalled", and
      // on this board the radio has been timing out beacons mid-download. Which of
      // the two happened is the difference between retrying and moving the device
      // closer to the router.
      if (!_http.connected()) {
        DEBUG_PRINTF("[UPD] link closed at %u/%u bytes (%lu ms)\n",
                     (unsigned)_written, (unsigned)_declared,
                     (unsigned long)(millis() - _started));
        return -1;
      }
      return 0; // nothing yet; the manager counts stalls
    }
    if (_written - _lastWitness >= 131072) {
      _lastWitness = _written;
      const unsigned long ms = millis() - _started;
      DEBUG_PRINTF("[UPD] %u/%u bytes, %lu kB/s, heap=%u\n",
                   (unsigned)_written, (unsigned)_declared,
                   ms ? (unsigned long)(_written / (ms / 1000 ? ms / 1000 : 1)) / 1024
                      : 0,
                   (unsigned)ESP.getFreeHeap());
    }
    return n;
  }

  bool writeChunk(const uint8_t *buf, size_t len) override {
    if (!_open || !_otaOpen)
      return false;
    // The digest covers the bytes the manifest promised, not whatever lands in
    // flash: the 4-byte padding written at the end must not enter it.
    if (mbedtls_sha256_update_ret(&_sha, buf, len) != 0)
      return false;

    // esp_ota_write expects lengths that are multiples of 4; the manager hands us
    // 1024-byte reads, but a truncated response could deliver any length, so a
    // tail of up to 3 bytes is carried in .bss instead of being written short.
    size_t i = 0;
    if (_tailLen > 0) {
      while (_tailLen < 4 && i < len)
        _tail[_tailLen++] = buf[i++];
      if (_tailLen == 4) {
        if (esp_ota_write(_ota, _tail, 4) != ESP_OK)
          return false;
        _tailLen = 0;
      }
    }
    const size_t aligned = (len - i) & ~(size_t)3;
    if (aligned > 0 && esp_ota_write(_ota, buf + i, aligned) != ESP_OK)
      return false;
    i += aligned;
    while (i < len)
      _tail[_tailLen++] = buf[i++];
    _written += (uint32_t)len;
    return true;
  }

  bool endImage() override {
    if (!_open)
      return false;
    _open = false;
    if (_stream) {
      _stream->stop();
      _stream = nullptr;
    }
    close(); // TLS first: the broker can come back while flash is being finished

    if (_tailLen > 0) {
      // 0xFF is erased flash, so the padding cannot make the image look longer
      // than the manifest declared.
      while (_tailLen < 4)
        _tail[_tailLen++] = 0xFF;
      if (esp_ota_write(_ota, _tail, 4) != ESP_OK) {
        failSequence();
        return false;
      }
    }

    uint8_t digest[32];
    if (!_shaInit || mbedtls_sha256_finish_ret(&_sha, digest) != 0) {
      failSequence();
      return false;
    }
    _shaInit = false;
    mbedtls_sha256_free(&_sha);
    static const char kHex[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
      _digestHex[i * 2] = kHex[digest[i] >> 4];
      _digestHex[i * 2 + 1] = kHex[digest[i] & 0x0F];
    }
    _digestHex[64] = '\0';

    // esp_ota_end validates the image header (magic, layout, its own checksum) and
    // closes the sequence. It does NOT make the slot bootable.
    if (esp_ota_end(_ota) != ESP_OK) {
      DEBUG_PRINTLN("[UPD] esp_ota_end rejected the image");
      _otaOpen = false;
      return false;
    }
    _otaOpen = false;
    _ended = true;
    DEBUG_PRINTF("[UPD] slot written and closed: heap=%u\n",
                 (unsigned)ESP.getFreeHeap());
    return true;
  }

  bool imageDigestHex(char *out, size_t cap) override {
    if (!_ended || cap < 65)
      return false;
    memcpy(out, _digestHex, 65);
    return true;
  }

  // Only ever reached for an image whose digest matched the signed manifest.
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

  void failSequence() {
    if (_otaOpen) {
      esp_ota_abort(_ota);
      _otaOpen = false;
    }
    if (_shaInit) {
      mbedtls_sha256_free(&_sha);
      _shaInit = false;
    }
  }

  void abortImage() override {
    _open = false;
    _written = 0;
    if (_stream) {
      _stream->stop();
      _stream = nullptr;
    }
    release();
  }

  uint32_t bytesWritten() const override { return _written; }

  void setUrls(const char *manifestUrl, const char *imageUrl) override {
    _manifestUrl = manifestUrl ? manifestUrl : "";
    _imageUrl = imageUrl ? imageUrl : "";
  }

  // Opens the image stream once the manifest has been accepted.
  //
  // This MUST ride the connection fetchManifest already established. A second
  // TLS handshake does not fit in what a boot has left after the first one: the
  // manifest verified at maxblock 59380 and the image then failed X509 at 40948
  // (board, 2026-12-27), because the CA chain, the peer chain and the 2x16 KB SSL
  // buffers are all allocated again. One session, one handshake, two GETs.
  bool openImageStream(const char *url) {
    if (!open(url, true))
      return false;
    const bool reused = _client != nullptr && _client->connected();
    DEBUG_PRINTF("[UPD] image stage: reused=%d heap=%u maxblock=%u\n",
                 (int)reused, (unsigned)ESP.getFreeHeap(),
                 (unsigned)ESP.getMaxAllocHeap());
    _http.begin(*_client, _url);
    _http.setReuse(true);
    _http.setTimeout(20000);
    _http.setConnectTimeout(10000);
    const int imgCode = getFollowingRedirects(_http);
    if (imgCode != HTTP_CODE_OK) {
      DEBUG_PRINTF("[UPD] image GET=%d\n", imgCode);
      release();
      return false;
    }
    _stream = _http.getStreamPtr();
    DEBUG_PRINTF("[UPD] image stream open: heap=%u maxblock=%u len=%d\n",
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                 _http.getSize());
    return _stream != nullptr;
  }

public:
  String urlManifest() const { return _manifestUrl.c_str(); }

private:

  // arduino core 2.x HTTPClient returns 3xx un-followed when it was given an
  // external client by reference, and a GitHub release asset is always two
  // hops (releases/latest -> releases/download -> release-assets host, each a
  // fresh TLS identity). Follow them explicitly, TLS-only, and force a real
  // reconnect per hop: with a by-reference client, http.end() leaves the
  // socket open, which would otherwise send hop N+1's request down hop N's
  // connection.
  int getFollowingRedirects(HTTPClient &http) {
    const char *locations[] = {"Location"};
    int code = 0;
    for (int hop = 0; hop <= 4; ++hop) {
      http.collectHeaders(locations, 1);
      code = http.GET();
      if (code == HTTP_CODE_OK || code < 0)
        return code;
      if (code != 301 && code != 302 && code != 303 && code != 307 &&
          code != 308)
        return code;
      const String loc = http.header("Location");
      http.end();
      _client->stop();
      if (!loc.startsWith("https://")) {
        DEBUG_PRINTLN("[UPD] redirect refused: not https");
        return code; // plain http is not an update path
      }
      DEBUG_PRINTF("[UPD] hop %d -> %.60s\n", hop, loc.c_str());
      // Witness: a FRESH client to the redirect target. If this says OK while
      // the redirected GET keeps failing, the reuse of _client across hosts is
      // the culprit (core 2.x WiFiClientSecure state after stop()).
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
    // The heap witness belongs here: an ESP32 TLS handshake wants ~40 KB
    // contiguous, and on this board (display sprites + AsyncTCP) a connect
    // that returns false is more often "no memory" than "no route". Without
    // this number the two are indistinguishable.
    // maxblock, not just heap: an X509 failure on a board with 90 KB of free
    // heap is a chain problem, but the same code returning the same error at
    // 30 KB of largest free block is an allocator problem. Those need opposite
    // fixes, and this is the only place the distinction is ever visible.
    DEBUG_PRINTF("[UPD] open heap=%u maxblock=%u url=%.60s\n",
                 ESP.getFreeHeap(), ESP.getMaxAllocHeap(), url.c_str());
    if (_client != nullptr) {
      // A live client means fetchManifest already handshaked; keeping it is the
      // whole point. Only a host change (a redirect) tears it down, below.
      _url = url;
      return true;
    }
    _client = new WiFiClientSecure();
    _client->setCACert(root_ca);
    _url = url;
    return true;
  }

  // Tears down the HTTPS side only. mqtt.resumeTls() is NOT called here: the
  // update flow has up to two sessions and MQTT must stay suspended between them,
  // or the broker reconnect would grab the heap back mid-update.
  void endSession() {
    _http.end();
    _stream = nullptr;
    if (_client != nullptr) {
      _client->stop();
      delete _client;
      _client = nullptr;
    }
    DEBUG_PRINTF("[UPD] session closed: heap=%u maxblock=%u\n",
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  }

  // Tears the HTTPS side down only - deliberately NOT the flash sequence.
  // endImage() closes the session while the esp_ota handle is still open and being
  // finalised, and aborting it from here is what made a fully downloaded image
  // report "slot write failed": failSequence() cancelled the handle and freed the
  // SHA context that the rest of endImage() then went on to use. Paths that
  // abandon the attempt call release() instead.
  void close() {
    mqtt.resumeTls();
    _http.end();
    _stream = nullptr;
    delete _client;
    _client = nullptr;
    DEBUG_PRINTF("[UPD] update path closed: heap=%u maxblock=%u\n",
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  }

  // Full abandonment: flash sequence and TLS session both gone. Used by every
  // failure path, so a half-written slot can never be left bootable or hold an
  // open esp_ota handle across an unrelated retry.
  void release() {
    failSequence();
    close();
  }

  String _url;
  std::string _manifestUrl;
  std::string _imageUrl;
  WiFiClientSecure *_client = nullptr;
  HTTPClient _http;
  WiFiClient *_stream = nullptr;
  uint32_t _declared = 0;
  uint32_t _written = 0;
  unsigned long _started = 0;
  uint32_t _lastWitness = 0;
  bool _open = false;
  const esp_partition_t *_part = nullptr;
  esp_ota_handle_t _ota = 0;
  bool _otaOpen = false;
  mbedtls_sha256_context _sha;
  bool _shaInit = false;
  uint8_t _tail[4] = {0};
  size_t _tailLen = 0;
  char _digestHex[65] = {0};
  bool _ended = false;
};

UpdateTransport *createUpdateTransport(const char *manifestUrl) {
  static EspUpdateTransport transport;
  transport.setUrls(manifestUrl ? manifestUrl : "", "");
  return &transport;
}

#endif // ARDUINO_ARCH_ESP32
