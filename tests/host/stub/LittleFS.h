// Host stub of LittleFS, backed by an in-memory map.
//
// Enough surface for the control layer: exists/remove/open with "w"/"r"/"a",
// and a File that behaves like Arduino's Print+Stream so ArduinoJson can
// serialize into it and read back from it. File contents survive for the whole
// test process, which is what lets a test assert "written by one ControlLogic,
// read by the next one" - the reboot scenario Wokwi cannot reproduce.
#ifndef TEST_HOST_LITTLEFS_H
#define TEST_HOST_LITTLEFS_H

#include "Arduino.h"
#include <map>
#include <string>

struct FsStore {
  std::map<std::string, std::string> files;
  bool mounted = false;
  // Set by a test to make every open() fail: emulates a full or unwritable
  // filesystem, which the firmware currently treats as "ignore silently".
  bool denyWrites = false;

  void reset() {
    files.clear();
    mounted = false;
    denyWrites = false;
  }
};

extern FsStore g_fs;

class File {
public:
  File() {}
  File(std::string path, bool writable, bool append)
      : path_(std::move(path)), writable_(writable), pos_(0) {
    if (append) {
      content_ = g_fs.files[path_];
      pos_ = content_.size();
    } else if (writable) {
      content_.clear();
    } else {
      auto it = g_fs.files.find(path_);
      if (it == g_fs.files.end()) {
        valid_ = false;
        return;
      }
      content_ = it->second;
    }
    valid_ = true;
  }

  operator bool() const { return valid_; }

  size_t write(const uint8_t *data, size_t len) {
    if (!valid_ || !writable_)
      return 0;
    content_.append(reinterpret_cast<const char *>(data), len);
    pos_ = content_.size();
    return len;
  }
  size_t write(uint8_t b) { return write(&b, 1); }
  size_t print(const char *s) { return write(reinterpret_cast<const uint8_t *>(s), strlen(s)); }
  size_t println(const char *s) { return print(s) + print("\n"); }
  size_t printf(const char *fmt, ...);

  int available() { return (int)(content_.size() - pos_); }
  int read() { return pos_ < content_.size() ? (uint8_t)content_[pos_++] : -1; }
  size_t readBytes(char *buf, size_t n) {
    size_t got = 0;
    while (got < n && pos_ < content_.size())
      buf[got++] = content_[pos_++];
    return got;
  }
  void close() {
    if (valid_ && writable_)
      g_fs.files[path_] = content_;
  }
  std::string dump() const { return content_; }

private:
  std::string path_;
  std::string content_;
  size_t pos_ = 0;
  bool writable_ = false;
  bool valid_ = false;
};

class LittleFSStub {
public:
  bool formatted = false;

  bool begin(bool formatOnFail = false) {
    (void)formatOnFail;
    g_fs.mounted = true;
    return true;
  }
  bool exists(const char *path) { return g_fs.files.count(path) > 0; }
  bool remove(const char *path) { return g_fs.files.erase(path) > 0; }
  bool rename(const char *from, const char *to) {
    auto it = g_fs.files.find(from);
    if (it == g_fs.files.end())
      return false;
    g_fs.files[to] = it->second;
    g_fs.files.erase(it);
    return true;
  }
  bool format() {
    g_fs.files.clear();
    formatted = true;
    return true;
  }
  bool wasFormatted() const { return formatted; }

  File open(const char *path, const char *mode = "r") {
    bool writable = mode && (strchr(mode, 'w') || strchr(mode, 'a'));
    if (writable && g_fs.denyWrites)
      return File();
    bool append = mode && strchr(mode, 'a');
    if (!writable && !append && !g_fs.files.count(path))
      return File();
    return File(path, writable, append);
  }
};

extern LittleFSStub LittleFS;

#endif // TEST_HOST_LITTLEFS_H
