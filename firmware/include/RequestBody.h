// Reassembles an AsyncWebServer request body from its chunks.
//
// The upload callback fires once per received chunk. Passing each chunk to a
// handler as if it were the whole body means a JSON payload that arrives split
// (routine above ~1 KB, and any slow link) deserializes to garbage or fails -
// and the handler then answers 200 to the first fragment.
//
// Header-only and allocation-free so tests/host can pin it: the buffer is the
// caller's, sized for the largest accepted body.

#ifndef REQUEST_BODY_H
#define REQUEST_BODY_H

#include <cstddef>
#include <cstdint>

class RequestBody {
public:
  // Returns true when the complete body is in the buffer and ready to parse.
  bool append(const uint8_t *data, size_t len, size_t index, size_t total,
              size_t capacity) {
    if (index == 0)
      reset();
    if (len > capacity - 1 || total > capacity - 1) {
      tooBig = true;
      return false;
    }
    if (index + len > total) {
      corrupt = true;
      return false;
    }
    if (static_cast<size_t>(filled) + len > capacity - 1) {
      // Chunks overlapped or arrived out of order.
      corrupt = true;
      return false;
    }
    for (size_t i = 0; i < len; i++)
      buf[filled++] = data[i];
    buf[filled] = '\0';
    return (index + len) == total;
  }

  // Bytes the buffer can hold, so callers cannot pass a capacity that does not
  // match this object (sizeof(data()) is a pointer, not the array).
  static size_t capacity() { return sizeof(buf) - 1; }

  const uint8_t *data() const { return buf; }
  size_t length() const { return filled; }
  bool rejected() const { return tooBig || corrupt; }
  bool tooLarge() const { return tooBig; }

  void reset() {
    filled = 0;
    tooBig = false;
    corrupt = false;
    buf[0] = '\0';
  }

private:
  size_t filled = 0;
  bool tooBig = false;
  bool corrupt = false;
  // Largest body accepted. A preset entry is a few hundred bytes; this is the
  // same ceiling the ApiQueue payload field uses.
  uint8_t buf[1024];
};

#endif // REQUEST_BODY_H
