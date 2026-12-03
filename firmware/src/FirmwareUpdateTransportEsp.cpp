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
#include "FirmwareUpdateTransport.h"
#include "FirmwareUpdateTransport.h"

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
    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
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
    if (_httpImage->GET() != HTTP_CODE_OK) {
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

  bool open(const String &url, bool secure) {
    if (!secure)
      return false; // plain HTTP is not an update path
    _client = new WiFiClientSecure();
    _client->setCACert(root_ca);
    _url = url;
    return true;
  }

  void close() {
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
