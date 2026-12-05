#include "FirmwareUpdateTransport.h"

// Off-device there is no HTTPS stack to bind to, and the update manager must
// still be constructible so its state machine stays testable.
#if !defined(ARDUINO_ARCH_ESP32)
UpdateTransport *createUpdateTransport(const char *) { return nullptr; }
#endif
