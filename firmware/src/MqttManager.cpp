#include "MqttManager.h"
#include "APIHandler.h"
#include "DisplayManager.h"
#include "RuntimeConfig.h"
#include "Uptime.h"
#include "FirmwareUpdateManager.h"
#include "FirmwareUpdateManager.h"
#include "MqttCommand.h"
#include "PIDAutotune.h"

extern PIDAutotune autotune;
extern DisplayManager display;

#include "ControlLogic.h"
#include "HardwareManager.h"
#include "HumidityControl.h"
#include <ArduinoJson.h>

// Trust anchors: one bundle for MQTT (EMQX Cloud) and for the update transport
// (GitHub). Chains verified live 2026-12-04:
//   DigiCert G2/G4/G5 - o18a6127.aka.eu-central-1.emqxsl.com:8883/:8084 today
//                      chains through Global Root G2 (leaf <- Encryption
//                      Everywhere DV G2 <- G2); G4 and both G5 roots are
//                      insurance so a DigiCert rollover cannot silence the
//                      device, and setCACert takes a bundle so they are free.
//   ISRG Root X1      - the cross-sign that closes the objects.githubusercontent
//                      .com chain (LE "YR1" -> Root YR -> X1).
//   Sectigo E46/R46   - github.com / api.github.com (both ECC and RSA variants).
//   USERTrust ECC     - older cross-sign of Sectigo's roots.
// Adding one is a copy/paste; nothing else has to change.
const char *root_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICOjCCAcGgAwIBAgIQQvLM2htpN0RfFf51KBC49DAKBggqhkjOPQQDAzBfMQsw
CQYDVQQGEwJHQjEYMBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1T
ZWN0aWdvIFB1YmxpYyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBFNDYwHhcN
MjEwMzIyMDAwMDAwWhcNNDYwMzIxMjM1OTU5WjBfMQswCQYDVQQGEwJHQjEYMBYG
A1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1TZWN0aWdvIFB1YmxpYyBT
ZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBFNDYwdjAQBgcqhkjOPQIBBgUrgQQA
IgNiAAR2+pmpbiDt+dd34wc7qNs9Xzjoq1WmVk/WSOrsfy2qw7LFeeyZYX8QeccC
WvkEN/U0NSt3zn8gj1KjAIns1aeibVvjS5KToID1AZTc8GgHHs3u/iVStSBDHBv+
6xnOQ6OjQjBAMB0GA1UdDgQWBBTRItpMWfFLXyY4qp3W7usNw/upYTAOBgNVHQ8B
Af8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAwNnADBkAjAn7qRa
qCG76UeXlImldCBteU/IvZNeWBj7LRoAasm4PdCkT0RHlAFWovgzJQxC36oCMB3q
4S6ILuH5px0CMk7yn2xVdOOurvulGu7t0vzCAxHrRVxgED1cf5kDW21USAGKcw==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFijCCA3KgAwIBAgIQdY39i658BwD6qSWn4cetFDANBgkqhkiG9w0BAQwFADBf
MQswCQYDVQQGEwJHQjEYMBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQD
Ey1TZWN0aWdvIFB1YmxpYyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBSNDYw
HhcNMjEwMzIyMDAwMDAwWhcNNDYwMzIxMjM1OTU5WjBfMQswCQYDVQQGEwJHQjEY
MBYGA1UEChMPU2VjdGlnbyBMaW1pdGVkMTYwNAYDVQQDEy1TZWN0aWdvIFB1Ymxp
YyBTZXJ2ZXIgQXV0aGVudGljYXRpb24gUm9vdCBSNDYwggIiMA0GCSqGSIb3DQEB
AQUAA4ICDwAwggIKAoICAQCTvtU2UnXYASOgHEdCSe5jtrch/cSV1UgrJnwUUxDa
ef0rty2k1Cz66jLdScK5vQ9IPXtamFSvnl0xdE8H/FAh3aTPaE8bEmNtJZlMKpnz
SDBh+oF8HqcIStw+KxwfGExxqjWMrfhu6DtK2eWUAtaJhBOqbchPM8xQljeSM9xf
iOefVNlI8JhD1mb9nxc4Q8UBUQvX4yMPFF1bFOdLvt30yNoDN9HWOaEhUTCDsG3X
ME6WW5HwcCSrv0WBZEMNvSE6Lzzpng3LILVCJ8zab5vuZDCQOc2TZYEhMbUjUDM3
IuM47fgxMMxF/mL50V0yeUKH32rMVhlATc6qu/m1dkmU8Sf4kaWD5QazYw6A3OAS
VYCmO2a0OYctyPDQ0RTp5A1NDvZdV3LFOxxHVp3i1fuBYYzMTYCQNFu31xR13NgE
SJ/AwSiItOkcyqex8Va3e0lMWeUgFaiEAin6OJRpmkkGj80feRQXEgyDet4fsZfu
+Zd4KKTIRJLpfSYFplhym3kT2BFfrsU4YjRosoYwjviQYZ4ybPUHNs2iTG7sijbt
8uaZFURww3y8nDnAtOFr94MlI1fZEoDlSfB1D++N6xybVCi0ITz8fAr/73trdf+L
HaAZBav6+CuBQug4urv7qv094PPK306Xlynt8xhW6aWWrL3DkJiy4Pmi1KZHQ3xt
zwIDAQABo0IwQDAdBgNVHQ4EFgQUVnNYZJX5khqwEioEYnmhQBWIIUkwDgYDVR0P
AQH/BAQDAgGGMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcNAQEMBQADggIBAC9c
mTz8Bl6MlC5w6tIyMY208FHVvArzZJ8HXtXBc2hkeqK5Duj5XYUtqDdFqij0lgVQ
YKlJfp/imTYpE0RHap1VIDzYm/EDMrraQKFz6oOht0SmDpkBm+S8f74TlH7Kph52
gDY9hAaLMyZlbcp+nv4fjFg4exqDsQ+8FxG75gbMY/qB8oFM2gsQa6H61SilzwZA
Fv97fRheORKkU55+MkIQpiGRqRxOF3yEvJ+M0ejf5lG5Nkc/kLnHvALcWxxPDkjB
JYOcCj+esQMzEhonrPcibCTRAUH4WAP+JWgiH5paPHxsnnVI84HxZmduTILA7rpX
DhjvLpr3Etiga+kFpaHpaPi8TD8SHkXoUsCjvxInebnMMTzD9joiFgOgyY9mpFui
TdaBJQbpdqQACj7LzTWb4OE4y2BThihCQRxEV+ioratF4yUQvNs+ZUH7G6aXD+u5
dHn5HrwdVw1Hr8Mvn4dGp+smWg9WY7ViYG4A++MnESLn/pmPNPW56MORcr3Ywx65
LvKRRFHQV80MNNVIIb/bE/FmJUNS0nAiNs2fxBx1IK1jcmMGDw4nztJqDby1ORrp
0XZ60Vzk50lJLVU3aPAaOpg+VBeHVOmmJ1CJeyAvP/+/oYtKR5j/K3tJPsMpRmAY
QqszKbrAKbkTidOIijlBO8n9pu0f9GBj39ItVQGL
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICjzCCAhWgAwIBAgIQXIuZxVqUxdJxVt7NiYDMJjAKBggqhkjOPQQDAzCBiDEL
MAkGA1UEBhMCVVMxEzARBgNVBAgTCk5ldyBKZXJzZXkxFDASBgNVBAcTC0plcnNl
eSBDaXR5MR4wHAYDVQQKExVUaGUgVVNFUlRSVVNUIE5ldHdvcmsxLjAsBgNVBAMT
JVVTRVJUcnVzdCBFQ0MgQ2VydGlmaWNhdGlvbiBBdXRob3JpdHkwHhcNMTAwMjAx
MDAwMDAwWhcNMzgwMTE4MjM1OTU5WjCBiDELMAkGA1UEBhMCVVMxEzARBgNVBAgT
Ck5ldyBKZXJzZXkxFDASBgNVBAcTC0plcnNleSBDaXR5MR4wHAYDVQQKExVUaGUg
VVNFUlRSVVNUIE5ldHdvcmsxLjAsBgNVBAMTJVVTRVJUcnVzdCBFQ0MgQ2VydGlm
aWNhdGlvbiBBdXRob3JpdHkwdjAQBgcqhkjOPQIBBgUrgQQAIgNiAAQarFRaqflo
I+d61SRvU8Za2EurxtW20eZzca7dnNYMYf3boIkDuAUU7FfO7l0/4iGzzvfUinng
o4N+LZfQYcTxmdwlkWOrfzCjtHDix6EznPO/LlxTsV+zfTJ/ijTjeXmjQjBAMB0G
A1UdDgQWBBQ64QmG1M8ZwpZ2dEl23OA1xmNjmjAOBgNVHQ8BAf8EBAMCAQYwDwYD
VR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAwNoADBlAjA2Z6EWCNzklwBBHU6+4WMB
zzuqQhFkoJ2UOQIReVx7Hfpkue4WQrO/isIJxOzksU0CMQDpKmFHjFJKS04YcPbW
RNZu9YO6bVi9JNlWSOrvxKJGgYhqOkbRqZtNyWHa0V1Xahg=
-----END CERTIFICATE-----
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
MIIFkDCCA3igAwIBAgIQBZsbV56OITLiOQe9p3d1XDANBgkqhkiG9w0BAQwFADBi
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSEwHwYDVQQDExhEaWdpQ2VydCBUcnVzdGVkIFJvb3Qg
RzQwHhcNMTMwODAxMTIwMDAwWhcNMzgwMTE1MTIwMDAwWjBiMQswCQYDVQQGEwJV
UzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3d3cuZGlnaWNlcnQu
Y29tMSEwHwYDVQQDExhEaWdpQ2VydCBUcnVzdGVkIFJvb3QgRzQwggIiMA0GCSqG
SIb3DQEBAQUAA4ICDwAwggIKAoICAQC/5pBzaN675F1KPDAiMGkz7MKnJS7JIT3y
ithZwuEppz1Yq3aaza57G4QNxDAf8xukOBbrVsaXbR2rsnnyyhHS5F/WBTxSD1If
xp4VpX6+n6lXFllVcq9ok3DCsrp1mWpzMpTREEQQLt+C8weE5nQ7bXHiLQwb7iDV
ySAdYyktzuxeTsiT+CFhmzTrBcZe7FsavOvJz82sNEBfsXpm7nfISKhmV1efVFiO
DCu3T6cw2Vbuyntd463JT17lNecxy9qTXtyOj4DatpGYQJB5w3jHtrHEtWoYOAMQ
jdjUN6QuBX2I9YI+EJFwq1WCQTLX2wRzKm6RAXwhTNS8rhsDdV14Ztk6MUSaM0C/
CNdaSaTC5qmgZ92kJ7yhTzm1EVgX9yRcRo9k98FpiHaYdj1ZXUJ2h4mXaXpI8OCi
EhtmmnTK3kse5w5jrubU75KSOp493ADkRSWJtppEGSt+wJS00mFt6zPZxd9LBADM
fRyVw4/3IbKyEbe7f/LVjHAsQWCqsWMYRJUadmJ+9oCw++hkpjPRiQfhvbfmQ6QY
uKZ3AeEPlAwhHbJUKSWJbOUOUlFHdL4mrLZBdd56rF+NP8m800ERElvlEFDrMcXK
chYiCd98THU/Y+whX8QgUWtvsauGi0/C1kVfnSD8oR7FwI+isX4KJpn15GkvmB0t
9dmpsh3lGwIDAQABo0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIB
hjAdBgNVHQ4EFgQU7NfjgtJxXWRM3y5nP+e6mK4cD08wDQYJKoZIhvcNAQEMBQAD
ggIBALth2X2pbL4XxJEbw6GiAI3jZGgPVs93rnD5/ZpKmbnJeFwMDF/k5hQpVgs2
SV1EY+CtnJYYZhsjDT156W1r1lT40jzBQ0CuHVD1UvyQO7uYmWlrx8GnqGikJ9yd
+SeuMIW59mdNOj6PWTkiU0TryF0Dyu1Qen1iIQqAyHNm0aAFYF/opbSnr6j3bTWc
fFqK1qI4mfN4i/RN0iAL3gTujJtHgXINwBQy7zBZLq7gcfJW5GqXb5JQbZaNaHqa
sjYUegbyJLkJEVDXCLG4iXqEI2FCKeWjzaIgQdfRnGTZ6iahixTXTBmyUEFxPT9N
cCOGDErcgdLMMpSEDQgJlxxPwO5rIHQw0uA5NBCFIRUBCOhVMt5xSdkoF1BN5r5N
0XWs0Mr7QbhDparTwwVETyw2m+L64kW4I1NsBm9nVX9GtUw/bihaeSbSpKhil9Ie
4u1Ki7wb/UdKDd9nZn6yW0HQO+T0O/QEY+nvwlQAUaCKKsnOeMzV6ocEGLPOr0mI
r/OSmbaz5mEP0oUA51Aa5BuVnRmhuZyxm7EAHu/QD09CbMkKvO5D+jpxpchNJqU1
/YldvIViHTLSoCtU7ZpXwdv6EM8Zt4tKG48BtieVU+i2iW1bvGjUI+iLUaJW+fCm
gKDWHrO8Dw9TdSmq6hN35N6MgSGtBxBHEa2HPQfRdbzP82Z+
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGTCCAZ+gAwIBAgIQCeCTZaz32ci5PhwLBCou8zAKBggqhkjOPQQDAzBOMQsw
CQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQsIEluYy4xJjAkBgNVBAMTHURp
Z2lDZXJ0IFRMUyBFQ0MgUDM4NCBSb290IEc1MB4XDTIxMDExNTAwMDAwMFoXDTQ2
MDExNDIzNTk1OVowTjELMAkGA1UEBhMCVVMxFzAVBgNVBAoTDkRpZ2lDZXJ0LCBJ
bmMuMSYwJAYDVQQDEx1EaWdpQ2VydCBUTFMgRUNDIFAzODQgUm9vdCBHNTB2MBAG
ByqGSM49AgEGBSuBBAAiA2IABMFEoc8Rl1Ca3iOCNQfN0MsYndLxf3c1TzvdlHJS
7cI7+Oz6e2tYIOyZrsn8aLN1udsJ7MgT9U7GCh1mMEy7H0cKPGEQQil8pQgO4CLp
0zVozptjn4S1mU1YoI71VOeVyaNCMEAwHQYDVR0OBBYEFMFRRVBZqz7nLFr6ICIS
B4CIfBFqMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MAoGCCqGSM49
BAMDA2gAMGUCMQCJao1H5+z8blUD2WdsJk6Dxv3J+ysTvLd6jLRl0mlpYxNjOyZQ
LgGheQaRnUi/wr4CMEfDFXuxoJGZSZOoPHzoRgaLLPIxAJSdYsiJvRmEFOml+wG4
DXZDjC5Ty3zfDBeWUA==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFZjCCA06gAwIBAgIQCPm0eKj6ftpqMzeJ3nzPijANBgkqhkiG9w0BAQwFADBN
MQswCQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQsIEluYy4xJTAjBgNVBAMT
HERpZ2lDZXJ0IFRMUyBSU0E0MDk2IFJvb3QgRzUwHhcNMjEwMTE1MDAwMDAwWhcN
NDYwMTE0MjM1OTU5WjBNMQswCQYDVQQGEwJVUzEXMBUGA1UEChMORGlnaUNlcnQs
IEluYy4xJTAjBgNVBAMTHERpZ2lDZXJ0IFRMUyBSU0E0MDk2IFJvb3QgRzUwggIi
MA0GCSqGSIb3DQEBAQUAA4ICDwAwggIKAoICAQCz0PTJeRGd/fxmgefM1eS87IE+
ajWOLrfn3q/5B03PMJ3qCQuZvWxX2hhKuHisOjmopkisLnLlvevxGs3npAOpPxG0
2C+JFvuUAT27L/gTBaF4HI4o4EXgg/RZG5Wzrn4DReW+wkL+7vI8toUTmDKdFqgp
wgscONyfMXdcvyej/Cestyu9dJsXLfKB2l2w4SMXPohKEiPQ6s+d3gMXsUJKoBZM
pG2T6T867jp8nVid9E6P/DsjyG244gXazOvswzH016cpVIDPRFtMbzCe88zdH5RD
nU1/cHAN1DrRN/BsnZvAFJNY781BOHW8EwOVfH/jXOnVDdXifBBiqmvwPXbzP6Po
sMH976pXTayGpxi0KcEsDr9kvimM2AItzVwv8n/vFfQMFawKsPHTDU9qTXeXAaDx
Zre3zu/O7Oyldcqs4+Fj97ihBMi8ez9dLRYiVu1ISf6nL3kwJZu6ay0/nTvEF+cd
Lvvyz6b84xQslpghjLSR6Rlgg/IwKwZzUNWYOwbpx4oMYIwo+FKbbuH2TbsGJJvX
KyY//SovcfXWJL5/MZ4PbeiPT02jP/816t9JXkGPhvnxd3lLG7SjXi/7RgLQZhNe
XoVPzthwiHvOAbWWl9fNff2C+MIkwcoBOU+NosEUQB+cZtUMCUbW8tDRSHZWOkPL
tgoRObqME2wGtZ7P6wIDAQABo0IwQDAdBgNVHQ4EFgQUUTMc7TZArxfTJc1paPKv
TiM+s0EwDgYDVR0PAQH/BAQDAgGGMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcN
AQEMBQADggIBAGCmr1tfV9qJ20tQqcQjNSH/0GEwhJG3PxDPJY7Jv0Y02cEhJhxw
GXIeo8mH/qlDZJY6yFMECrZBu8RHANmfGBg7sg7zNOok992vIGCukihfNudd5N7H
PNtQOa27PShNlnx2xlv0wdsUpasZYgcYQF+Xkdycx6u1UQ3maVNVzDl92sURVXLF
O4uJ+DQtpBflF+aZfTCIITfNMBc9uPK8qHWgQ9w+iUuQrm0D4ByjoJYJu32jtyoQ
REtGBzRj7TG5BO6jm5qu5jF49OokYTurWGT/u4cnYiWB39yhL/btp/96j1EuMPik
AdKFOV8BmZZvWltwGUb+hmA+rYAQCd05JS9Yf7vSdPD3Rh9GOUrYU9DzLjtxpdRv
/PNn5AeP3SYZ4Y1b+qOTEZvpyDrDVWiakuFSdjjo4bq9+0/V77PnSIMx8IIh47a+
p6tv75/fTM8BuGJqIz3nCU2AG3swpMPdB380vqQmsvZB6Akd4yCYqjdP//fx4ilw
MUc/dNAUFvohigLVigmUdy7yWSiLfFCSCmZ4OIN1xLVaqBHG5cGdZlXPU8Sv13WF
qUITVuwhd4GTWgzqltlJyqEI8pc7bZsEGCREjnwB8twl2F6GmrE52/WRMmrRpnCK
ovfepEWFJqgejF0pW8hL2JpqA15w8oVPbEtoL8pU9ozaMv7Da4M/OMZ+
-----END CERTIFICATE-----
)EOF";

MqttManager::MqttManager(ControlLogic *control, HardwareManager *hardware,
                         APIHandler *api, SafetyManager *safety)
    : _control(control), _hardware(hardware), _api(api), _safety(safety),
      _lastReconnectAttempt(0), _lastStatusPublish(0), _lastKp(0.0f),
      _lastKi(0.0f), _lastKd(0.0f), _lastHKp(0.0f), _lastHKi(0.0f),
      _isFirstPublishPostBoot(true), _lastMetricsPublish(0) {
  _mqttClient.setClient(_wifiClient);
  _mqttClient.setBufferSize(1024);
}

void MqttManager::begin() {
  setupTls();
  _mqttClient.setBufferSize(
      2048); // Ensure buffer is large enough for status JSON
  _mqttClient.setServer(netconf.broker(), netconf.port());
  // Without a socket timeout a half-open TLS link (the ESP32's usual fate when
  // an AP restarts) leaves PubSubClient blocking inside loop() until the task
  // watchdog prints, because loop() is also where the control law runs.
  _mqttClient.setSocketTimeout(2);
  _mqttClient.setCallback(
      [this](char *topic, byte *payload, unsigned int length) {
        this->callback(topic, payload, length);
      });

  // Seed the drift baselines from the parameters that are actually loaded.
  // _lastHKp/_lastHKi were never initialized at all, so the first update()
  // compared the stored gains against indeterminate memory: the device either
  // announced a change that never happened, or missed the first real one
  // because the garbage happened to match. control.begin() has already run, so
  // these are the values restored from NVS, not the Config.h defaults. The
  // -1.0f sentinels went too: they guaranteed one spurious publish per boot on
  // top of the one reconnect() already sends.
  if (_control) {
    _control->getPIDParameters(_lastKp, _lastKi, _lastKd);
    uint64_t unusedVersion = 0;
    _control->getHumidityPIParameters(_lastHKp, _lastHKi, unusedVersion);
  }
}

void MqttManager::setupTls() { _wifiClient.setCACert(root_ca); }

void MqttManager::update() {
  // Publish the journal whenever it moved (called from loop(), which drives the
  // update machine one line earlier).
  if (_mqttClient.connected() &&
      (updateJournal.state() != _lastPublishedUpdateState ||
       strcmp(updateManager.availableVersion(), _lastPublishedAvailable) != 0))
    publishUpdateStatus();

  if (netconf.broker()[0] == '\0') {
    return;
  }

  if (!_mqttClient.connected()) {
    const unsigned long now = millis();
    // CRITICAL FIX: Only attempt MQTT reconnect if WiFi is actually connected
    if (WiFi.status() == WL_CONNECTED) {
      // Exponential backoff 10 -> 20 -> 40 ... 300 s with up to +/-20 % jitter.
      // A fixed 10 s retry against a broker that is down for an hour is 360
      // TLS handshakes per device: the jitter is what stops a fleet of them
      // reconnecting in lockstep after a power cut.
      if (now - _lastReconnectAttempt > (long)_reconnectBackoffMs) {
        _lastReconnectAttempt = now;
        if (reconnect()) {
          _reconnectBackoffMs = MQTT_RECONNECT_BASE_MS;
        } else {
          unsigned long next = _reconnectBackoffMs * 2;
          if (next > MQTT_RECONNECT_MAX_MS)
            next = MQTT_RECONNECT_MAX_MS;
          long jitter = (long)(next / 5) * (long)(random(-100, 100)) / 100;
          _reconnectBackoffMs = (unsigned long)((long)next + jitter);
          if (_reconnectBackoffMs < MQTT_RECONNECT_BASE_MS)
            _reconnectBackoffMs = MQTT_RECONNECT_BASE_MS;
        }
      }
    } else {
      // If WiFi is not connected, reset the timer so we don't burst connect
      // immediately after WiFi up
      _lastReconnectAttempt = now;
    }
  } else {
    _mqttClient.loop();

    // Automatic PID parameter synchronization
    // If parameters changed (e.g. via REST API), broadcast them to all MQTT
    // clients
    float cKp, cKi, cKd;
    _control->getPIDParameters(cKp, cKi, cKd);
    if (abs(cKp - _lastKp) > 0.001f || abs(cKi - _lastKi) > 0.001f ||
        abs(cKd - _lastKd) > 0.001f) {
      _lastKp = cKp;
      _lastKi = cKi;
      _lastKd = cKd;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected PID parameter change, broadcasting...");
    }

    // Humidity PI sync
    float chKp, chKi;
    uint64_t chVer;
    _control->getHumidityPIParameters(chKp, chKi, chVer);
    if (abs(chKp - _lastHKp) > 0.001f || abs(chKi - _lastHKi) > 0.001f) {
      _lastHKp = chKp;
      _lastHKi = chKi;
      publishPIDParameters();
      DEBUG_PRINTLN("[MQTT] Detected Humidity PI change, broadcasting...");
    }

    // Publish metrics every 5 minutes
    unsigned long now = millis();
    if (now - _lastMetricsPublish > 300000) { // 5 minutes
      _lastMetricsPublish = now;
      publishMetrics();
    }
  }
}

void MqttManager::loop() { update(); }

boolean MqttManager::reconnect() {
  DEBUG_PRINT("Attempting MQTT connection...");

  // SET STATIC CLIENT ID: Using a static ID (device ID) ensures that
  // if the ESP32 reconnects, the broker immediately terminates the
  // old session. This prevents 'ghost' offline messages from the LWT.
  String clientId = String("ESP32-") + netconf.deviceId();

  _mqttClient.setKeepAlive(30); // Higher keepalive

  String availTopic = String("chamber/") + netconf.deviceId() + "/availability";
  const char *willTopic = availTopic.c_str();

  // cleanSession = false: a device that dropped while the broker held QoS 1
  // commands should receive them on reconnect instead of losing them. The
  // static client id is what makes the session addressable.
  if (_mqttClient.connect(clientId.c_str(), netconf.mqttUser(), netconf.mqttPassword(),
                          willTopic, 1, true, "offline", false)) {
    DEBUG_PRINTLN("connected");
    String setTopic = String("chamber/") + netconf.deviceId() + "/set";
    String presetSetTopic = String("chamber/") + netconf.deviceId() + "/preset/set";
    String pidSetTopic = String("chamber/") + netconf.deviceId() + "/pid/set";
    String humPidSetTopic =
        String("chamber/") + netconf.deviceId() + "/pid/humidity/set";
    String autotuneSetTopic = String("chamber/") + netconf.deviceId() + "/autotune/set";
    String updateSetTopic =
        String("chamber/") + netconf.deviceId() + "/update/request";
    // Without this the chamber is unreachable-after-blackout: the new firmware
    // deliberately does not re-energize on its own, and until now the only way to
    // confirm was a finger on the panel or the device-served page (LAN only).
    String rearmSetTopic =
        String("chamber/") + netconf.deviceId() + "/rearm/request";
    _mqttClient.subscribe(setTopic.c_str(), 1);
    _mqttClient.subscribe(presetSetTopic.c_str(), 1);
    _mqttClient.subscribe(pidSetTopic.c_str(), 1);
    _mqttClient.subscribe(humPidSetTopic.c_str(), 1);
    _mqttClient.subscribe(autotuneSetTopic.c_str(), 1);
    _mqttClient.subscribe(updateSetTopic.c_str(), 1);
    _mqttClient.subscribe(rearmSetTopic.c_str(), 1);
    // The dashboard needs the journal even when it is not looking at a live
    // telemetry stream, so the state is retained on its own topic.
    publishUpdateStatus();

    publishLog("success", "MQTT", "Connesso al Broker");
    // Availability reflects the broker connection, not the sensor: the device
    // is reachable before the first valid measurement, and waiting for one
    // would leave the retained LWT "offline" in place while it is in fact up.
    _mqttClient.publish(availTopic.c_str(), "online", true);
    publishPresets();
    publishPIDParameters();
    return true;
  } else {
    DEBUG_PRINT("failed, rc=");
    DEBUG_PRINT(_mqttClient.state());
    DEBUG_PRINTLN(" (Will retry after WiFi is stable)");
    return false;
  }
}

namespace {

// Largest MQTT payload accepted on any subscribed topic. Anything larger is
// dropped before a buffer is allocated (R4); no variable-length stack array.
constexpr unsigned int kMaxMqttPayload = 2048;

// Read the optional PID version counter. Absent means "no versioning" (0).
// Present but not a non-negative integer is an error: the whole update is
// dropped rather than applied with version 0, which would defeat the
// last-write-wins check and let a stale update overwrite a newer one.
bool readPidVersion(JsonObjectConst doc, uint64_t &version) {
  version = 0;
  if (!doc.containsKey("ver"))
    return true;
  return readVersion(doc["ver"], version);
}

} // namespace

void MqttManager::callback(char *topic, byte *payload, unsigned int length) {
  // R4: reject oversized payloads BEFORE building any buffer.
  if (length > kMaxMqttPayload) {
    DEBUG_PRINTF("[MQTT] Dropped oversized payload on %s (length=%u, max=%u)\n",
                 topic, length, kMaxMqttPayload);
    return; // never log payload contents
  }

  // Fixed-size stack buffer; length is provably <= kMaxMqttPayload here.
  char jsonBuffer[kMaxMqttPayload + 1];
  memcpy(jsonBuffer, payload, length);
  jsonBuffer[length] = '\0';

  // Keep the existing deserializeJson error path.
  DynamicJsonDocument doc(kMaxMqttPayload);
  DeserializationError error = deserializeJson(doc, jsonBuffer);

  if (error) {
    DEBUG_PRINTF("[MQTT] JSON Parse Error: %s\n", error.c_str());
    return;
  }

  String sTopic = String(topic);
  DEBUG_PRINTF("[MQTT] Received on Topic: %s (Length: %d)\n", sTopic.c_str(),
               length);

  // --- ROBUST ROUTING ---
  String base = String("chamber/") + netconf.deviceId();
  // The device segment must equal netconf.deviceId(); anything else falls through to
  // the unmatched-topic drop below.
  bool isControlSet = (sTopic == base + "/set");
  bool isPresetSet = (sTopic == base + "/preset/set");
  bool isPidSet = (sTopic == base + "/pid/set");
  bool isHumPidSet = (sTopic == base + "/pid/humidity/set");
  bool isAutotuneSet = (sTopic == base + "/autotune/set");
  bool isUpdateSet = (sTopic == base + "/update/request");
  bool isRearmSet = (sTopic == base + "/rearm/request");

  // Diagnostics (visible in webapp)
  if (isControlSet)
    publishLog("info", "MQTT-Route", "Target: Control/Active");
  if (isPresetSet)
    publishLog("info", "MQTT-Route", "Target: Presets");
  if (isPidSet)
    publishLog("info", "MQTT-Route", "Target: Thermal PID");
  if (isHumPidSet)
    publishLog("info", "MQTT-Route", "Target: Humidity PID");
  if (isAutotuneSet)
    publishLog("info", "MQTT-Route", "Target: Autotune");

  // 1. CONTROL COMMANDS
  if (isControlSet) {
    // One hardened parser; no string read without a type check, no nullptr
    // strcmp, no bool/string-to-number coercion. Unknown keys are ignored;
    // malformed commands are dropped with kind == NONE.
    // One kind per message: an `action` wins over `mode`/setpoints, and a
    // payload carrying both is not a combined command. Anything the parser
    // does not recognise leaves `cmd` untouched and yields NONE.
    Command cmd;
    CommandKind kind = parseCommand(jsonBuffer, length, cmd);

    if (kind == CommandKind::START_PROGRAM) {
      const bool started =
          _control->startProgram(String(cmd.programName), cmd.temperature,
                                 cmd.humidity, cmd.durationMinutes);
      if (!started) {
        publishLog("warn", "Control",
                   "Avvio programma rifiutato: autotune attivo o durata "
                   "non valida");
      }
      publishAck(cmd.msgId, "start_program", started,
                 started ? "" : "autotune attivo o durata non valida");
      DEBUG_PRINTF("[MQTT] Start program '%s' temp=%.1f hum=%.1f dur=%lu min\n",
                   cmd.programName, cmd.temperature, cmd.humidity,
                   (unsigned long)cmd.durationMinutes);
    } else if (kind == CommandKind::STOP_PROGRAM) {
      _control->stopProgram();
      publishAck(cmd.msgId, "stop_program", true, "");
    } else if (kind != CommandKind::NONE) {
      // Manual setpoints (applied only when numeric; 0.0 counts). A rejection
      // is reported on /log: the dashboard has no return value to read.
      bool applied = true;
      const char *reason = "";
      if (cmd.hasTemperature &&
          !_control->setTemperatureSetpoint(cmd.temperature)) {
        applied = false;
        reason = "autotune in corso";
        publishLog("warn", "Control", "Setpoint temperatura rifiutato");
      }
      DEBUG_PRINTF("[MQTT] Setpoint Temp -> %.1f\n", cmd.temperature);
      if (cmd.hasHumidity && !_control->setHumiditySetpoint(cmd.humidity)) {
        applied = false;
        reason = "autotune in corso";
        publishLog("warn", "Control", "Setpoint umidita' rifiutato");
      }
      DEBUG_PRINTF("[MQTT] Setpoint Hum -> %.1f\n", cmd.humidity);
      // Mode
      if (kind == CommandKind::SET_MODE) {
        const bool toManual = cmd.mode == CommandMode::MANUAL;
        if (!_control->setMode(toManual ? MODE_MANUAL : MODE_AUTO)) {
          applied = false;
          reason = "autotune in corso";
          publishLog("warn", "Control", "Cambio modalita' rifiutato");
        }
      }
      publishAck(cmd.msgId, kind == CommandKind::SET_MODE ? "mode" : "setpoints",
                 applied, reason);
    }
  }

  // 2. PRESET MANAGEMENT
  else if (isPresetSet) {
    String action = doc["action"].as<String>();
    String msg;

    if (action == "create_preset") {
      if (_api->handleCreatePreset(payload, length, msg)) {
        publishLog("success", "Presets", "Programma creato");
        publishPresets();
      } else {
        publishLog("error", "Presets", msg.c_str());
      }
    } else if (action == "update_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleUpdatePreset(id, payload, length, msg)) {
        publishLog("success", "Presets", "Programma aggiornato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Update fallito");
    } else if (action == "delete_preset") {
      String id = doc["id"] | "";
      if (id != "" && _api->handleDeletePreset(id, msg)) {
        publishLog("success", "Presets", "Programma eliminato");
        publishPresets();
      } else
        publishLog("error", "Presets", "Eliminazione fallita");
    } else if (action == "request_presets") {
      publishPresets();
    }
  }

  // 3. PID PARAMETERS
  else if (isPidSet) {
    uint64_t version = 0;
    if (!readPidVersion(doc.as<JsonObjectConst>(), version)) {
      DEBUG_PRINTLN("[MQTT] PID update dropped: 'ver' is not a valid integer");
      return;
    }

    if (doc.containsKey("reset") && doc["reset"] == true) {
      if (!_control->setPIDParameters(PID_KP, PID_KI, PID_KD, version)) {
        publishLog("warn", "Control", "Reset PID rifiutato (versione obsoleta)");
      } else {
        publishLog("success", "Control",
                   "Parametri PID ripristinati ai valori di default");
      }
    } else if (doc.containsKey("kp") && doc.containsKey("ki") &&
               doc.containsKey("kd")) {
      // Shared numeric reader; a non-numeric kp/ki/kd skips the update.
      float kp = 0.0f, ki = 0.0f, kd = 0.0f;
      if (readNumber(doc["kp"], kp) && readNumber(doc["ki"], ki) &&
          readNumber(doc["kd"], kd)) {
        if (_control->setPIDParameters(kp, ki, kd, version)) {
          publishLog("success", "Control", "Parametri PID aggiornati via MQTT");
        } else {
          publishLog("warn", "Control",
                     "PID rifiutato: guadagno fuori range 0-100 o versione "
                     "obsoleta");
        }
      } else {
        DEBUG_PRINTLN("[MQTT] PID update skipped: kp/ki/kd not numeric");
      }
    }
    publishPIDStatus(version, "ram");
  }

  // 4. HUMIDITY PI PARAMETERS
  else if (isHumPidSet) {
    uint64_t version = 0;
    if (!readPidVersion(doc.as<JsonObjectConst>(), version)) {
      DEBUG_PRINTLN("[MQTT] PI update dropped: 'ver' is not a valid integer");
      return;
    }
    if (doc.containsKey("reset") && doc["reset"] == true) {
      if (_control->setHumidityPIParameters(HUM_PI_KP, HUM_PI_KI, version)) {
        _lastHKp = HUM_PI_KP;
        _lastHKi = HUM_PI_KI;
        publishLog("success", "Control", "Parametri PI Umidità ripristinati");
      } else {
        publishLog("warn", "Control",
                   "Reset PI rifiutato (versione obsoleta)");
      }
    } else if (doc.containsKey("kp") && doc.containsKey("ki")) {
      // Shared numeric reader; a non-numeric kp/ki skips the update.
      float kp = 0.0f, ki = 0.0f;
      if (readNumber(doc["kp"], kp) && readNumber(doc["ki"], ki)) {
        if (_control->setHumidityPIParameters(kp, ki, version)) {
          _lastHKp = kp;
          _lastHKi = ki;
          publishLog("success", "Control", "Parametri PI Umidità aggiornati");
        } else {
          publishLog("warn", "Control",
                     "PI umidita' rifiutato: fuori range o versione obsoleta");
        }
      } else {
        DEBUG_PRINTLN("[MQTT] Humidity PI update skipped: kp/ki not numeric");
      }
    }
    publishPIDStatus(version, "status");
  }

  // 5. AUTOTUNE CONTROL
  // 4a. REMOTE RE-ARM. `confirm:true` is mandatory: a stray, empty or replayed
  // message must never close 230 V. The broker credential is the authority here,
  // and the action is logged and acked so there is a record of who did it.
  else if (isRearmSet) {
    StaticJsonDocument<192> rdoc;
    if (deserializeJson(rdoc, jsonBuffer, length) != DeserializationError::Ok) {
      publishLog("warn", "Rearm", "payload non valido");
      return;
    }
    const char *rid = rdoc["requestId"] | "";
    if (rdoc["confirm"].is<bool>() && rdoc["confirm"].as<bool>()) {
      _rearmPending = true;
      strncpy(_rearmId, rid, sizeof(_rearmId) - 1);
      _rearmId[sizeof(_rearmId) - 1] = '\0';
      DEBUG_PRINTLN("[MQTT] Riarmo remoto richiesto");
    } else {
      publishLog("warn", "Rearm", "richiesta senza confirm:true - ignorata");
      publishRearmAck(rid, false, "confirm:true mancante");
    }
  }

  else if (isUpdateSet) {
    // Device-pull only: this topic can ask the chamber to fetch and install a
    // signed manifest. It cannot carry firmware, and nothing is installed that
    // the compiled public key does not verify.
    StaticJsonDocument<256> req;
    if (deserializeJson(req, jsonBuffer, length) != DeserializationError::Ok) {
      publishLog("warn", "Update", "payload di richiesta non valido");
      return;
    }
    const char *requestId = req["requestId"] | "";
    const char *releaseId = req["releaseId"] | "";
    if (requestId[0] == '\0' || releaseId[0] == '\0') {
      publishLog("warn", "Update", "richiesta senza requestId o releaseId");
      return;
    }
    const uint32_t nowEpoch = (uint32_t)time(nullptr);
    const bool accepted =
        updateManager.request(requestId, releaseId, nowEpoch, UPDATE_LEASE_SECONDS);

    StaticJsonDocument<256> ack;
    ack["requestId"] = requestId;
    ack["releaseId"] = releaseId;
    ack["accepted"] = accepted;
    ack["reason"] =
        accepted ? "lease granted"
                 : "lease vivo di un'altra richiesta, o clock non sincronizzato";
    String ackBuffer;
    serializeJson(ack, ackBuffer);
    String ackTopic = String("chamber/") + netconf.deviceId() + "/update/ack";
    _mqttClient.publish(ackTopic.c_str(), ackBuffer.c_str(), false);

    publishLog(accepted ? "success" : "warn", "Update",
               accepted ? "Aggiornamento richiesto"
                        : "Richiesta aggiornamento rifiutata: lease attivo o clock assente");
  }

  else if (isAutotuneSet) {
    String action = doc["action"] | "";
    String type = doc["type"] | "thermal";
    String msg;

    if (action == "start") {
      if (type == "thermal" || type == "temp") {
        if (_api->handleAutotuneStart(msg)) {
          publishLog("success", "Autotune",
                     "Calibrazione Termica avviata correttamente");
        } else {
          publishLog("error", "Autotune", msg.c_str());
        }
      } else if (type == "humidity" || type == "hum") {
        if (_api->handleHumidityAutotuneStart(msg)) {
          publishLog("success", "Autotune",
                     "Calibrazione Umidità avviata correttamente");
        } else {
          publishLog("error", "Autotune", msg.c_str());
        }
      }
    } else if (action == "abort") {
      if (type == "thermal" || type == "temp") {
        _api->handleAutotuneAbort(msg);
        publishLog("info", "Autotune", "Calibrazione Termica interrotta");
      } else if (type == "humidity" || type == "hum") {
        _api->handleHumidityAutotuneAbort(msg);
        publishLog("info", "Autotune", "Calibrazione Umidità interrotta");
      }
    }
  }

  // 6. UNMATCHED TOPIC: drop and log once. Never log payloads (may carry a
  // token) and never log credentials.
  else {
    DEBUG_PRINTF("[MQTT] Dropped message on unmatched topic: %s\n",
                 sTopic.c_str());
  }
}

void MqttManager::publishPresets() {
  if (!_mqttClient.connected())
    return;

  String json = _api->getPresetsJson();
  String topic = String("chamber/") + netconf.deviceId() + "/preset/list";

  // Publish with retain so clients get the list immediately on connect
  _mqttClient.publish(topic.c_str(), json.c_str(), true);

  DEBUG_PRINTLN("--- DEBUG: MQTT presets published ---");
}

void MqttManager::publishPIDParameters() {
  // Echo the version the device actually applied. This path runs when the
  // controller changed by itself (REST, panel, autotune commit); with ver = 0 the
  // browser compared it against a Date.now() watermark and rejected every such
  // message, so a tuning change made at the device never reached an open tab.
  publishPIDStatus(_control ? _control->getLastAppliedVersion() : 0, "status");
}

void MqttManager::publishPIDStatus(uint64_t clientVer, const char *status) {
  if (!_mqttClient.connected())
    return;

  float kp, ki, kd;
  _control->getPIDParameters(kp, ki, kd);

  StaticJsonDocument<512> doc;
  doc["kp"] = round(kp * 100) / 100.0;
  doc["ki"] = round(ki * 100) / 100.0;
  doc["kd"] = round(kd * 100) / 100.0;
  doc["ver"] = clientVer;
  doc["fw_seq"] = _control->getFwSeq();
  doc["status"] = status;

  // Add Humidity PI
  float h_kp, h_ki;
  uint64_t h_ver;
  _control->getHumidityPIParameters(h_kp, h_ki, h_ver);
  JsonObject h_pid = doc.createNestedObject("humidity_pid");
  h_pid["kp"] = round(h_kp * 100) / 100.0;
  h_pid["ki"] = round(h_ki * 100) / 100.0;

  // Boot flag: notify clients of firmware restart
  if (_isFirstPublishPostBoot) {
    doc["boot"] = true;
    _isFirstPublishPostBoot = false;
    DEBUG_PRINTLN("[PID] Boot flag set - first publish after restart");
  }

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/pid/status";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), true); // Retained

  DEBUG_PRINTF("[PID] Published status: ver=%llu, fw_seq=%u, status=%s\n",
               clientVer, _control->getFwSeq(), status);
}

bool MqttManager::consumeRearmRequest(char *idOut, size_t cap) {
  if (!_rearmPending)
    return false;
  _rearmPending = false;
  if (idOut && cap) {
    strncpy(idOut, _rearmId, cap - 1);
    idOut[cap - 1] = '\0';
  }
  _rearmId[0] = '\0';
  return true;
}

void MqttManager::publishRearmAck(const char *requestId, bool applied,
                                  const char *reason) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<192> doc;
  doc["requestId"] = requestId ? requestId : "";
  doc["applied"] = applied;
  doc["reason"] = reason ? reason : "";
  doc["pending_rearm"] = _control ? _control->isAwaitingRearm() : false;
  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/rearm/ack";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);
}

void MqttManager::publishUpdateStatus() {
  if (!_mqttClient.connected())
    return;
  const UpdateState s = updateJournal.state();
  // Retained, so it is written on every change. The journal only moves on
  // operator action or during an update, so this is a handful of writes.
  _lastPublishedUpdateState = s;
  strncpy(_lastPublishedAvailable, updateManager.availableVersion(),
          sizeof(_lastPublishedAvailable) - 1);

  StaticJsonDocument<320> doc;
  doc["state"] = updateStateText(s);
  doc["release_id"] = updateJournal.releaseId();
  doc["request_id"] = updateJournal.requestId();
  doc["reason"] = updateJournal.reason();
  doc["boot_attempts"] = updateJournal.bootAttempts();
  doc["lease_expires_at"] = updateJournal.leaseExpiresAt();
  doc["device_id"] = netconf.deviceId();
  // What the device's own availability poll found. Read-only for the dashboard:
  // a release is not offered by the UI, it is reported by the device.
  doc["available_release"] = updateManager.availableRelease();
  doc["available_version"] = updateManager.availableVersion();
  doc["availability_reason"] = updateManager.availabilityReason();
  doc["installed_version"] = FIRMWARE_VERSION;
  doc["firmware_version"] = FIRMWARE_VERSION;

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/update/status";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), true);
}

void MqttManager::publishAck(const char *msgId, const char *kind, bool applied,
                             const char *reason) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<256> doc;
  doc["msgId"] = msgId ? msgId : "";
  doc["kind"] = kind ? kind : "unknown";
  doc["applied"] = applied;
  if (reason && reason[0])
    doc["reason"] = reason;
  doc["device_id"] = netconf.deviceId();
  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/set/ack";
  // Not retained: an ack is about one command, not the current world state.
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);
}

void MqttManager::publishStatus(float temp, float hum, bool heater,
                                bool humidifier, const char *mode) {
  if (!_mqttClient.connected())
    return;

  if (millis() - _lastStatusPublish > MQTT_STATUS_INTERVAL) {
    _lastStatusPublish = millis();
    DynamicJsonDocument doc(2048);
    doc["temperature"] = temp;
    doc["humidity"] = hum;
    doc["heater"] = heater;
    doc["humidifier"] = humidifier;
    doc["mode"] = mode;
    doc["device_id"] = netconf.deviceId();
    // A remote operator must see the same truth the panel shows: after a reboot
    // the targets are back and the outputs are not.
    doc["pending_rearm"] = _control->isAwaitingRearm();
    doc["ip"] = WiFi.localIP().toString();
    doc["uptime"] = uptimeSeconds();
    doc["version"] = FIRMWARE_VERSION;
    doc["sensor"] = "SHT40";
    doc["rssi"] = WiFi.RSSI();
    doc["heater_power"] = HEATER_TOTAL_POWER;

    // Calculate energy (Wh) = P(W) * t(h)
    // heaterOnTime is in ms, so t(h) = heaterOnTime / 3600000
    unsigned long heaterMs = _safety->getHeaterOnTime();
    float cycleWh = (HEATER_TOTAL_POWER * heaterMs) / 3600000.0f;
    doc["cycle_energy"] = cycleWh;
    doc["cycle_cost"] = (cycleWh / 1000.0f) * ENERGY_COST_KWH;

    // PID Debugging
    float p, i, d, out;
    _control->getPIDDebug(p, i, d, out);
    JsonObject pidDebug = doc.createNestedObject("pid_debug");
    pidDebug["p"] = p;
    pidDebug["i"] = i;
    pidDebug["d"] = d;
    pidDebug["output"] = out;

    // Humidity Debug
    float h_dc, h_int;
    _control->getHumidityDebug(h_dc, h_int);
    JsonObject humDebug = doc.createNestedObject("humidity_debug");
    humDebug["dc"] = round(h_dc * 10) / 10.0;
    humDebug["int"] = round(h_int * 10) / 10.0;

    JsonObject setpoints = doc.createNestedObject("setpoints");
    setpoints["temperature"] = _control->getTemperatureSetpoint();
    setpoints["humidity"] = _control->getHumiditySetpoint();

    JsonObject limits = doc.createNestedObject("limits");
    limits["tempMax"] = TEMP_SAFETY_MAX;
    limits["tempMin"] = TEMP_SAFETY_MIN;
    limits["heaterTimeout"] = MAX_HEATER_ON_TIME / 60000;

    JsonObject activeProg = doc.createNestedObject("active_program");
    bool isActive = _control->isProgramActive();
    activeProg["active"] = isActive;
    if (isActive) {
      activeProg["name"] = _control->getProgramName();
      activeProg["remaining"] = _control->getProgramRemainingSeconds();
    }

    DEBUG_PRINTF(
        "--- DEBUG: MQTT status publishing. programActive: %d, name: %s ---\n",
        isActive, isActive ? _control->getProgramName().c_str() : "N/A");

    // Autotune Status Integration
    JsonObject atStatus = doc.createNestedObject("autotune");
    bool thermalRunning = autotune.isRunning();

    // Only the thermal side exists; the humidity branch reported a fake 50%.
    atStatus["running"] = thermalRunning;
    atStatus["type"] = thermalRunning ? "thermal" : "none";

    if (thermalRunning) {
      atStatus["state"] = autotune.getStateString();
      atStatus["progress"] = autotune.getProgress();
    } else {
      atStatus["state"] = "Idle";
      atStatus["progress"] = 0;
    }

    String buffer;
    serializeJson(doc, buffer);
    String topic = String("chamber/") + netconf.deviceId() + "/status";
    _mqttClient.publish(topic.c_str(), buffer.c_str(), true);
  }
}

void MqttManager::publishLog(const char *level, const char *component,
                             const char *message) {
  if (!_mqttClient.connected())
    return;
  StaticJsonDocument<256> doc;
  doc["level"] = level;
  doc["component"] = component;
  doc["message"] = message;
  char buffer[256];
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/log";
  _mqttClient.publish(topic.c_str(), buffer, false);
}

void MqttManager::publishMetrics() {
  if (!_mqttClient.connected())
    return;

  StaticJsonDocument<256> doc;
  doc["pid_writes"] = _control->metrics.totalWrites;
  doc["pid_errors"] = _control->metrics.failedWrites;
  doc["nvs_crc_errors"] = _control->metrics.crcErrors;
  doc["fw_seq"] = _control->getFwSeq();

  String buffer;
  serializeJson(doc, buffer);
  String topic = String("chamber/") + netconf.deviceId() + "/metrics";
  _mqttClient.publish(topic.c_str(), buffer.c_str(), false);

  DEBUG_PRINTF("[Metrics] Published: writes=%u, errors=%u, crc_errors=%u\n",
               _control->metrics.totalWrites, _control->metrics.failedWrites,
               _control->metrics.crcErrors);
}
