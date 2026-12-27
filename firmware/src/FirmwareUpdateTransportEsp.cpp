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
#include <Update.h>
#include <WiFiClientSecure.h>

// Defined in MqttManager.cpp: one trust anchor list, not two that can drift.
extern const char *root_ca;

class EspUpdateTransport : public UpdateTransport {
public:
  bool fetchManifest(char *buf, size_t cap, size_t &len) override {
    if (!open(urlManifest(), true))
      return false;

    HTTPClient http;
    http.begin(*_client, _url);
    http.setTimeout(15000);
    http.setConnectTimeout(10000);
    const int code = getFollowingRedirects(http);
    if (code != HTTP_CODE_OK) {
      // Without this line the only trace is "manifest fetch failed": an HTTP
      // status (302 means redirect-following died, 404 means the asset name is
      // wrong) and a negative HTTPClient error (-1 connection, -4 TLS) are
      // different worlds, and on a board behind 4G this is the only witness.
      DEBUG_PRINTF("[UPD] manifest GET=%d\n", code);
      http.end();
      close();
      return false;
    }
    const int available = http.getSize();
    if (available < 0 || (size_t)available + 1 > cap) {
      http.end();
      close();
      return false; // unknown length or too large for the caller's buffer
    }
    WiFiClient *stream = http.getStreamPtr();
    size_t got = 0;
    const unsigned long started = millis();
    while (got < (size_t)available && http.connected() &&
           millis() - started < 30000) {
      const size_t space = (size_t)available - got;
      const int n = stream->readBytes(buf + got, space > 512 ? 512 : space);
      if (n <= 0)
        break;
      got += (size_t)n;
    }
    http.end();
    close();
    if (got != (size_t)available)
      return false;
    buf[got] = '\0';
    len = got;
    return true;
  }

  bool openImage(const ReleaseManifest &m) override {
    return openImageStream(m.url);
  }

  bool beginImage(uint32_t size) override {
    _declared = size;
    _written = 0;
    if (!Update.begin(size, U_FLASH))
      return false;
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
    yield();
    const int n = _stream->readBytes(out, want > 1024 ? 1024 : want);
    if (n <= 0)
      return 0; // nothing yet; the manager counts stalls
    return n;
  }

  bool writeChunk(const uint8_t *buf, size_t len) override {
    if (!_open)
      return false;
    if (Update.write(const_cast<uint8_t *>(buf), len) != len)
      return false;
    _written += (uint32_t)len;
    return true;
  }

  bool endImage() override {
    if (!_open)
      return false;
    _open = false;
    if (!_stream)
      return false;
    _stream->stop();
    close();
    // end() verifies the image magic and, with SetMD5/SHA helpers below, the
    // length; a false return means the slot was NOT marked bootable.
    return Update.end(false);
  }

  void abortImage() override {
    if (_open)
      Update.abort();
    _open = false;
    _written = 0;
    if (_stream)
      _stream->stop();
    close();
  }

  uint32_t bytesWritten() const override { return _written; }

  void setUrls(const char *manifestUrl, const char *imageUrl) override {
    _manifestUrl = manifestUrl ? manifestUrl : "";
    _imageUrl = imageUrl ? imageUrl : "";
  }

  // Opens the image stream once the manifest has been accepted. Kept separate
  // from fetchManifest so a rejected manifest never opens a second connection.
  bool openImageStream(const char *url) {
    if (!open(url, true))
      return false;
    _httpImage = new HTTPClient();
    _httpImage->begin(*_client, _url);
    _httpImage->setTimeout(20000);
    const int imgCode = getFollowingRedirects(*_httpImage);
    if (imgCode != HTTP_CODE_OK) {
      DEBUG_PRINTF("[UPD] image GET=%d\n", imgCode);
      delete _httpImage;
      _httpImage = nullptr;
      close();
      return false;
    }
    _stream = _httpImage->getStreamPtr();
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
    _client = new WiFiClientSecure();
    _client->setCACert(root_ca);
    _url = url;
    return true;
  }

  void close() {
    mqtt.resumeTls();
    delete _httpImage;
    _httpImage = nullptr;
    _stream = nullptr;
    delete _client;
    _client = nullptr;
  }

  String _url;
  std::string _manifestUrl;
  std::string _imageUrl;
  WiFiClientSecure *_client = nullptr;
  HTTPClient *_httpImage = nullptr;
  WiFiClient *_stream = nullptr;
  uint32_t _declared = 0;
  uint32_t _written = 0;
  bool _open = false;
};

UpdateTransport *createUpdateTransport(const char *manifestUrl) {
  static EspUpdateTransport transport;
  transport.setUrls(manifestUrl ? manifestUrl : "", "");
  return &transport;
}

#endif // ARDUINO_ARCH_ESP32
