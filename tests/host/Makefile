# Host unit tests for the control layer.
#
# Four firmware translation units are compiled natively against the stubs in
# stub/ with a fake clock. The fake clock is why this target exists: 45 minutes
# of autotune or 30 minutes of runtime guard cost zero wall-clock time here,
# which no Wokwi run can do (each minute costs quota and runs in real time).
#
#   make run     build and execute
#
# ArduinoJson comes from the PlatformIO dependency cache; if it is missing,
# run `pio run -e wokwi` once to populate firmware/.pio/libdeps.

CXX        ?= g++
ROOT       := ../..
FW         := $(ROOT)/firmware
ARDUINOJSON := $(FW)/.pio/libdeps/wokwi/ArduinoJson

# The auth tests exercise tokenMatches() against whatever API_TOKEN the build
# provides. Pin a literal so the suite is hermetic: without this, a developer
# machine silently picks up firmware/include/secrets.h through AuthToken.h and
# a clean CI checkout would run the same tests against an empty token instead.
HOST_API_TOKEN := host-test-token-0123456789abcdef
CXXFLAGS   := -std=gnu++17 -g -O0 -Wall -Wno-unused-parameter -Wno-reorder \
              -DAPI_TOKEN=\"$(HOST_API_TOKEN)\" \
              -I stub -I $(FW)/include -I $(ARDUINOJSON) -I $(ARDUINOJSON)/src

SOURCES    := test_main.cpp stubs.cpp \
              $(FW)/src/AuthToken.cpp \
              $(FW)/src/BootReporter.cpp \
              $(FW)/src/ControlLogic.cpp \
              $(FW)/src/FirmwareUpdateManager.cpp \
              $(FW)/src/RuntimeConfig.cpp \
              $(FW)/src/HumidityControl.cpp \
              $(FW)/src/LoopController.cpp \
              $(FW)/src/MqttCommand.cpp \
              $(FW)/src/PIDAutotune.cpp \
              $(FW)/src/ReleaseManifest.cpp \
              $(FW)/src/SafetyManager.cpp \
              $(FW)/src/TemporalPwm.cpp \
              $(FW)/src/UpdateJournal.cpp

BUILD      := build
BIN        := $(BUILD)/run

.PHONY: run clean
run: $(BIN)
	@./$(BIN)

$(BIN): $(SOURCES) $(wildcard stub/*.h stub/rom/*.h)
	@test -d $(ARDUINOJSON) || { echo "missing $(ARDUINOJSON) - run: pio run -e wokwi"; exit 1; }
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ $(SOURCES)

clean:
	rm -rf $(BUILD)
