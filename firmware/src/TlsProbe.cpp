// TLS host probe (env:tlsprobe only; compiled out of every shipped build).
//
// Why this file exists: the device refused a signed release with the single
// string "manifest fetch failed", which is what X509 failure, HTTP failure and
// an out-of-memory connect all look like from the broker. It cost a full day to
// tell them apart by reading code. This probe separates them in one boot and
// prints mbedtls' own verdict.
//
// Measured result on the board, 2026-12-08, with the esp32dev image (heap ~97 KB,
// max allocatable block 47 KB):
//
//   OTA host, anchor = GTS Root R1 (RSA-4096)   X509 verify FAILED in ~120 ms
//   OTA host, anchor = GTS WR1    (RSA-2048)    trusted, GET 200, 3 of 3
//   ECDSA host,  anchor = GTS WE1 (ECDSA P-256) trusted, GET 200, 2 of 2
//   OTA host, setInsecure()                     trusted, GET 200
//
// The 4096 case is not memory: it had more contiguous heap than every passing
// case. An RSA-4096 signature verification does not complete on this
// (pre-DSA) ESP32, which is also why GitHub release assets - whose chain
// terminates in an RSA-4096 root - were never reachable from here.
#ifdef TLS_PROBE_TEST

#include "TlsProbe.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "Config.h"
#include "RuntimeConfig.h"
#include "esp_heap_caps.h"
#include "mbedtls/ssl.h"
#include "mbedtls/version.h"

// Defined in MqttManager.cpp: the bundle the device actually ships with.
extern const char *root_ca;

namespace {
// The counter-example, kept on purpose: without it a future reader cannot see
// what the bundle is NOT, and the passing lines prove nothing.
const char *CA_RSA_4096_ROOT = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
)EOF";

// Core 2.x keeps the context protected and exposes lastError only into a char
// buffer; the verify flags are the diagnosis, so the probe borrows them.
class ProbeClient : public WiFiClientSecure {
 public:
  uint32_t verifyFlags() {
    if (sslclient == nullptr) return 0xFFFFFFFFu;
    return (uint32_t)mbedtls_ssl_get_verify_result(&sslclient->ssl_ctx);
  }
  void printNegotiated() {
    if (sslclient == nullptr) return;
    char dn[128] = {0};
    Serial.printf("[PROBE]   suite=%s\n",
                  mbedtls_ssl_get_ciphersuite(&sslclient->ssl_ctx));
    const mbedtls_x509_crt *peer =
        mbedtls_ssl_get_peer_cert(&sslclient->ssl_ctx);
    if (peer != nullptr) {
      mbedtls_x509_dn_gets(dn, sizeof(dn), &peer->subject);
      Serial.printf("[PROBE]   peer subject=%.60s\n", dn);
      mbedtls_x509_dn_gets(dn, sizeof(dn), &peer->issuer);
      Serial.printf("[PROBE]   peer issuer =%.60s\n", dn);
    }
  }
};

struct Probe {
  const char *label;
  const char *host;
  const char *path;
  uint16_t port;
  const char *ca;  // nullptr => use the shipped root_ca
  bool insecure;
  // true: let HTTPClient open the TLS connection, exactly like the update
  // transport does. false: connect explicitly first. C++11 (this core) makes a
  // default member initializer here non-aggregate, so the flag is spelled out
  // in every row instead.
  bool viaHttp;
};

char otaHost[128];
char otaPath[128];

// Read the OTA target out of the configuration instead of repeating it here: a
// probe that tests a hardcoded host proves nothing about the host in use.
void splitManifestUrl() {
  char url[256];
  snprintf(url, sizeof(url), UPDATE_MANIFEST_URL, netconf.deviceId());
  const char *scheme = strstr(url, "://");
  const char *rest = (scheme != nullptr) ? scheme + 3 : url;
  const char *slash = strchr(rest, '/');
  const size_t hostLen = (slash != nullptr) ? (size_t)(slash - rest) : strlen(rest);
  snprintf(otaHost, sizeof(otaHost), "%.*s", (int)hostLen, rest);
  snprintf(otaPath, sizeof(otaPath), "%s",
           (slash != nullptr) ? slash : "/manifest.json");
}

const char *CA_TWO = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH
MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG
9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI
2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx
1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ
q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz
tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ
vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP
BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV
5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY
1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4
NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG
Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91
8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe
pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl
MrY=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFCzCCAvOgAwIBAgIQf9niwtIEigR0tieibQhopzANBgkqhkiG9w0BAQsFADBH
MQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExM
QzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMjMxMjEzMDkwMDAwWhcNMjkwMjIw
MTQwMDAwWjA7MQswCQYDVQQGEwJVUzEeMBwGA1UEChMVR29vZ2xlIFRydXN0IFNl
cnZpY2VzMQwwCgYDVQQDEwNXUjEwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEK
AoIBAQDPbjYWircr7kaYAx1TcA937qNLoHK+jyMtwkfGj1yN+T3mGo7uMyINyRFI
uLBizvRpDXICfd7VJg/DbpvPfg7XIM/GkDujggbaOp3/bFa/3OlhlEXkabxPD8kT
wK1hRHIggdAPK55oamJqj4oiV3lpK+IkM352YyxdvFFpfiMHsf92gfHuuFi1azUV
76HmSCg5lzHZBx+Vp56uz5i8no2KA+Gwl01Qb5NMSh/4233xkJkVf+OW7e4xgepy
PVId3yVkpQtwqp7oqLlHyKdaECVgb0Lh1z/njwzwwoNGMyDmS3cEdqFop10VGO/Y
KHc1rQ6tRuRibuKq+MzvN34PJrMHAgMBAAGjgf4wgfswDgYDVR0PAQH/BAQDAgGG
MB0GA1UdJQQWMBQGCCsGAQUFBwMBBggrBgEFBQcDAjASBgNVHRMBAf8ECDAGAQH/
AgEAMB0GA1UdDgQWBBRmaUnU3iqckQPPiQ4kuA4wA26ILjAfBgNVHSMEGDAWgBTk
rysmcRorSCeFL1JmLO/wiRNxPjA0BggrBgEFBQcBAQQoMCYwJAYIKwYBBQUHMAKG
GGh0dHA6Ly9pLnBraS5nb29nL3IxLmNydDArBgNVHR8EJDAiMCCgHqAchhpodHRw
Oi8vYy5wa2kuZ29vZy9yL3IxLmNybDATBgNVHSAEDDAKMAgGBmeBDAECATANBgkq
hkiG9w0BAQsFAAOCAgEATuazCBEgkWAn+VGQTQIY7rjBidUihJfm1t/mTjo7KQR+
3iDx4o2L06oeF0Q3wpKYpQgI/TeMqUlYMWQmZbWPE0PX8pfsVAE5E5tVOjh34bNA
JwDPVnsZVJwzN3nw5BGQ7sxRspFzIcM/qbbTpNeXf9II4Wsk2+Tv6FSVFZUL3/0u
HradbruDWjRQ4IZ7mYqKiEqk08dpOZ+TmBzwykEGy1/IXberb6Ap1SSnn2+RI7t6
N/fqPCrwwFjp8kg1G6etRATGBaPYCx+GjJMFPX+k97Alvoj3/98SvqdegLPYEPjv
xUclHpiKLD63NMmVarVQddIL6kOvTe5k0pnxRnR+mndGHIQc77TLbcZFeja56Pyn
lSqmer578c7CBrPqo1BVmPyWUK+v6sGuzs7Mq7QQaxVs4710cI/MpPp1ovxMVt17
ENKxLk34LpEKAKVmqwnzbHHRjhXNeCC984XDOwLEp0K4MzHl8ZOWJQAakCdVlFC+
PyA3GP2JX/QLoqWNHGuN9c9vLObDhHVs/L+65De+OdnnjpFGI9xxtsNyRsyaHdFA
f5z7ulOoXDXkHCCej/Ehs5docReNt16W2xbH/EBuirJrOzFE2rtALxksl1TdEjOf
IKXOJfUqQeVI5+hA7V+n1+A/n7Npg0S+5ODytWh5XW54ccN1drJnMK54ttozh0c=
-----END CERTIFICATE-----
)EOF";

const char *CA_WR1_ONLY = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFCzCCAvOgAwIBAgIQf9niwtIEigR0tieibQhopzANBgkqhkiG9w0BAQsFADBH
MQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExM
QzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMjMxMjEzMDkwMDAwWhcNMjkwMjIw
MTQwMDAwWjA7MQswCQYDVQQGEwJVUzEeMBwGA1UEChMVR29vZ2xlIFRydXN0IFNl
cnZpY2VzMQwwCgYDVQQDEwNXUjEwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEK
AoIBAQDPbjYWircr7kaYAx1TcA937qNLoHK+jyMtwkfGj1yN+T3mGo7uMyINyRFI
uLBizvRpDXICfd7VJg/DbpvPfg7XIM/GkDujggbaOp3/bFa/3OlhlEXkabxPD8kT
wK1hRHIggdAPK55oamJqj4oiV3lpK+IkM352YyxdvFFpfiMHsf92gfHuuFi1azUV
76HmSCg5lzHZBx+Vp56uz5i8no2KA+Gwl01Qb5NMSh/4233xkJkVf+OW7e4xgepy
PVId3yVkpQtwqp7oqLlHyKdaECVgb0Lh1z/njwzwwoNGMyDmS3cEdqFop10VGO/Y
KHc1rQ6tRuRibuKq+MzvN34PJrMHAgMBAAGjgf4wgfswDgYDVR0PAQH/BAQDAgGG
MB0GA1UdJQQWMBQGCCsGAQUFBwMBBggrBgEFBQcDAjASBgNVHRMBAf8ECDAGAQH/
AgEAMB0GA1UdDgQWBBRmaUnU3iqckQPPiQ4kuA4wA26ILjAfBgNVHSMEGDAWgBTk
rysmcRorSCeFL1JmLO/wiRNxPjA0BggrBgEFBQcBAQQoMCYwJAYIKwYBBQUHMAKG
GGh0dHA6Ly9pLnBraS5nb29nL3IxLmNydDArBgNVHR8EJDAiMCCgHqAchhpodHRw
Oi8vYy5wa2kuZ29vZy9yL3IxLmNybDATBgNVHSAEDDAKMAgGBmeBDAECATANBgkq
hkiG9w0BAQsFAAOCAgEATuazCBEgkWAn+VGQTQIY7rjBidUihJfm1t/mTjo7KQR+
3iDx4o2L06oeF0Q3wpKYpQgI/TeMqUlYMWQmZbWPE0PX8pfsVAE5E5tVOjh34bNA
JwDPVnsZVJwzN3nw5BGQ7sxRspFzIcM/qbbTpNeXf9II4Wsk2+Tv6FSVFZUL3/0u
HradbruDWjRQ4IZ7mYqKiEqk08dpOZ+TmBzwykEGy1/IXberb6Ap1SSnn2+RI7t6
N/fqPCrwwFjp8kg1G6etRATGBaPYCx+GjJMFPX+k97Alvoj3/98SvqdegLPYEPjv
xUclHpiKLD63NMmVarVQddIL6kOvTe5k0pnxRnR+mndGHIQc77TLbcZFeja56Pyn
lSqmer578c7CBrPqo1BVmPyWUK+v6sGuzs7Mq7QQaxVs4710cI/MpPp1ovxMVt17
ENKxLk34LpEKAKVmqwnzbHHRjhXNeCC984XDOwLEp0K4MzHl8ZOWJQAakCdVlFC+
PyA3GP2JX/QLoqWNHGuN9c9vLObDhHVs/L+65De+OdnnjpFGI9xxtsNyRsyaHdFA
f5z7ulOoXDXkHCCej/Ehs5docReNt16W2xbH/EBuirJrOzFE2rtALxksl1TdEjOf
IKXOJfUqQeVI5+hA7V+n1+A/n7Npg0S+5ODytWh5XW54ccN1drJnMK54ttozh0c=
-----END CERTIFICATE-----
)EOF";

const char *CA_WE1_ONLY = R"EOF(
-----BEGIN CERTIFICATE-----
MIICnzCCAiWgAwIBAgIQf/MZd5csIkp2FV0TttaF4zAKBggqhkjOPQQDAzBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjQwHhcNMjMxMjEzMDkwMDAwWhcNMjkwMjIwMTQw
MDAwWjA7MQswCQYDVQQGEwJVUzEeMBwGA1UEChMVR29vZ2xlIFRydXN0IFNlcnZp
Y2VzMQwwCgYDVQQDEwNXRTEwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAARvzTr+
Z1dHTCEDhUDCR127WEcPQMFcF4XGGTfn1XzthkubgdnXGhOlCgP4mMTG6J7/EFmP
LCaY9eYmJbsPAvpWo4H+MIH7MA4GA1UdDwEB/wQEAwIBhjAdBgNVHSUEFjAUBggr
BgEFBQcDAQYIKwYBBQUHAwIwEgYDVR0TAQH/BAgwBgEB/wIBADAdBgNVHQ4EFgQU
kHeSNWfE/6jMqeZ72YB5e8yT+TgwHwYDVR0jBBgwFoAUgEzW63T/STaj1dj8tT7F
avCUHYwwNAYIKwYBBQUHAQEEKDAmMCQGCCsGAQUFBzAChhhodHRwOi8vaS5wa2ku
Z29vZy9yNC5jcnQwKwYDVR0fBCQwIjAgoB6gHIYaaHR0cDovL2MucGtpLmdvb2cv
ci9yNC5jcmwwEwYDVR0gBAwwCjAIBgZngQwBAgEwCgYIKoZIzj0EAwMDaAAwZQIx
AOcCq1HW90OVznX+0RGU1cxAQXomvtgM8zItPZCuFQ8jSBJSjz5keROv9aYsAm5V
sQIwJonMaAFi54mrfhfoFNZEfuNMSQ6/bIBiNLiyoX46FohQvKeIoJ99cx7sUkFN
7uJW
-----END CERTIFICATE-----
)EOF";

const Probe kProbes[] = {
    // Ordered by what a pass/fail actually decides. 1a is the candidate fix
    // (drop the anchor the broker does not use): if it passes here, the shipped
    // config needs no infrastructure change and no web-server surgery.
    {"1a. CLEAN window, 2 anchors (G2 + WR1), HTTPClient", otaHost, otaPath, 443,
     CA_TWO, false, true},
    {"1b. 2 anchors, explicit connect", otaHost, otaPath, 443, CA_TWO, false,
     false},
    {"1c. 1 anchor (WR1 only), HTTPClient", otaHost, otaPath, 443, CA_WR1_ONLY,
     false, true},
    // Control: an ECDSA chain has always verified here, in every memory state.
    {"2. ECDSA host (unpkg/WE1) via HTTPClient", "unpkg.com",
     "/react@18.3.1/package.json", 443, CA_WE1_ONLY, false, true},
    {"3. broker, shipped 3-anchor bundle", netconf.broker(), "/", 8883, nullptr,
     false, false},
};

const char *flagName(uint32_t f) {
  if (f == 0) return "trusted";
  static char buf[96];
  buf[0] = 0;
  if (f & 0x0001) strcat(buf, "EXPIRED ");
  if (f & 0x0002) strcat(buf, "REVOKED ");
  if (f & 0x0004) strcat(buf, "CN_MISMATCH ");
  if (f & 0x0008) strcat(buf, "NOT_TRUSTED ");
  if (f & 0x0010) strcat(buf, "INVALID ");
  if (f & 0x0020) strcat(buf, "UNKNOWN_CA ");
  if (f & 0x0100) strcat(buf, "FUTURE ");
  if (f & 0x0400) strcat(buf, "KEY_USAGE ");
  if (f & 0x0800) strcat(buf, "EXT_KEY_USAGE ");
  if (f & 0x8000) strcat(buf, "OTHER ");
  return buf;
}

void runOne(const Probe &p) {
  ProbeClient client;
  char errbuf[128];
  if (p.insecure)
    client.setInsecure();
  else
    client.setCACert(p.ca != nullptr ? p.ca : root_ca);

  Serial.printf("\n[PROBE] %s\n", p.label);
  IPAddress ip;
  if (WiFi.hostByName(p.host, ip))
    Serial.printf("[PROBE]   ip=%s\n", ip.toString().c_str());
  else
    Serial.println("[PROBE]   DNS FAIL");
  Serial.printf("[PROBE]   heap=%u maxblock=%u mbedtls=%s\n",
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(),
                MBEDTLS_VERSION_STRING);
  // BIGNUM - Memory allocation failed with 59 KB of contiguous 8-bit heap free
  // is not a shortage of heap: mbedtls_entropy_init() allocates a 2048-byte
  // DMA-capable ring buffer for the adc/ring collector and a 2048-byte UDP
  // socket (lwIP NETDBALLOC, also DMA) for the espressif_pseudo_rand_32 time
  // source. Those come from the DMA pool, and the display, AsyncTCP and the
  // flash cache eat from the same pool. This is the only number that tells a
  // chain problem from a DMA-starved one.
  Serial.printf("[PROBE]   dma_free=%u dma_largest=%u internal_free=%u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

  if (p.viaHttp) {
    // Exactly what FirmwareUpdateTransportEsp does: hand the URL to HTTPClient
    // and let it connect. If this fails where the explicit connect succeeds, the
    // difference is in the HTTPClient path, not in the certificate.
    HTTPClient http;
    Serial.printf("[PROBE]   http.begin -> %d\n",
                  (int)http.begin(client, String("https://") + p.host + p.path));
    http.setTimeout(15000);
    http.setConnectTimeout(10000);
    const int code = http.GET();
    Serial.printf("[PROBE]   VIA HTTPCLIENT GET %s -> %d\n", p.path, code);
    http.end();
    client.stop();
    return;
  }
  const unsigned long t0 = millis();
  if (!client.connect(p.host, p.port)) {
    client.lastError(errbuf, sizeof(errbuf));
    Serial.printf("[PROBE]   HANDSHAKE FAIL after %lu ms: %s\n",
                  (unsigned long)(millis() - t0), errbuf);
    return;
  }
  const uint32_t flags = client.verifyFlags();
  Serial.printf("[PROBE]   HANDSHAKE OK in %lu ms, verify=0x%04x (%s)\n",
                (unsigned long)(millis() - t0), (unsigned)flags,
                flagName(flags));
  client.printNegotiated();

  if (p.port != 443) {  // the broker speaks MQTT, not HTTP
    client.stop();
    return;
  }
  HTTPClient http;
  http.begin(client, String("https://") + p.host + p.path);
  http.setTimeout(15000);
  const int code = http.GET();
  Serial.printf("[PROBE]   GET %s -> %d (len=%d)\n", p.path, code,
                http.getSize());
  http.end();
  client.stop();
  delay(500);
}
}  // namespace

// Same bytes, same server, same TLS session, no flash write at all. This is the
// discriminator between the two remaining explanations for every update download
// dying with BEACON_TIMEOUT ~10 s in at -73 dBm: the radio cannot carry sustained
// traffic from this spot, or esp_ota_write's cache-disabled windows starve the
// WiFi driver. If this completes, the fix belongs to the write path; if it dies
// the same way, no amount of firmware will help and the device needs to be closer
// to the router.
void runBulkDownloadProbe() {
  // Must mirror the shipped transport: this host is verified with the single-anchor
  // update bundle, not the broker's. Probing with root_ca after the split would
  // measure a configuration no release ever ships.
  extern const char *update_ca;
  ProbeClient client;
  client.setCACert(update_ca);
  HTTPClient http;
  const char *host = "fermentation-chamber-ota.vercel.app";
  const char *path = "/firmware-chamber-001.bin";
  Serial.printf("\n[BULK] %s%s heap=%u maxblock=%u\n", host, path,
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  if (!client.connect(host, 443)) {
    char err[128];
    client.lastError(err, sizeof(err));
    Serial.printf("[BULK] handshake FAIL: %s\n", err);
    return;
  }
  Serial.println("[BULK] handshake OK");
  http.begin(client, String("https://") + host + path);
  http.setReuse(true);
  http.setTimeout(20000);
  const int code = http.GET();
  const int total = http.getSize();
  Serial.printf("[BULK] GET -> %d, len=%d\n", code, total);
  if (code != HTTP_CODE_OK || total <= 0) {
    http.end();
    client.stop();
    return;
  }
  static uint8_t sink[1024];
  WiFiClient *st = http.getStreamPtr();
  int got = 0;
  const unsigned long t0 = millis();
  unsigned long lastPrint = t0;
  while (got < total && client.connected() && millis() - t0 < 180000) {
    const int n = st->readBytes(sink, sizeof(sink));
    if (n <= 0) {
      if (!st->available() && !client.connected()) {
        Serial.printf("[BULK] link died at %d/%d bytes (%lu ms)\n", got, total,
                      (unsigned long)(millis() - t0));
        break;
      }
      delay(50);
      continue;
    }
    got += n;
    if (millis() - lastPrint > 5000) {
      lastPrint = millis();
      Serial.printf("[BULK] %d/%d bytes, heap=%u maxblock=%u\n", got, total,
                    (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    }
  }
  const unsigned long ms = millis() - t0;
  Serial.printf("[BULK] done: %d/%d in %lu ms (%lu kB/s), connected=%d\n", got,
                total, (unsigned long)ms,
                ms ? (unsigned long)(got / (ms / 1000 ? ms / 1000 : 1)) / 1024 : 0,
                (int)client.connected());
  http.end();
  client.stop();
}

void runTlsProbe() {
  splitManifestUrl();
  Serial.println("\n==================== TLS PROBE ====================");
  Serial.println("[PROBE] never connects to the broker, never touches a relay");
  for (const Probe &p : kProbes) runOne(p);
  runBulkDownloadProbe();
  Serial.println("================== PROBE DONE ===================");
  for (;;) delay(1000);
}

#endif  // TLS_PROBE_TEST
