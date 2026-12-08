#pragma once
// Diagnostic entry point, see firmware/src/TlsProbe.cpp. Linked only into
// env:tlsprobe (build_flags -DTLS_PROBE_TEST=1); every shipped build drops it.
void runTlsProbe();
