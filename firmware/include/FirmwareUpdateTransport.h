#ifndef FIRMWARE_UPDATE_TRANSPORT_H
#define FIRMWARE_UPDATE_TRANSPORT_H

#include <Arduino.h>

class UpdateTransport;

// Builds the device's HTTPS transport, or nullptr where one does not exist (the
// host harness). The caller owns the returned object for the life of the program.
UpdateTransport *createUpdateTransport(const char *manifestUrl);

#endif
