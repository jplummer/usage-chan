# Short names for the everyday commands. Run `make` on its own to list them.
#
# These wrap `pio` and change nothing about how it builds or uploads: the
# upload fixes in scripts/ load from platformio.ini either way.

# pipx installs pio here, and it may not be on the PATH.
PIO ?= $(HOME)/.local/bin/pio
SIM_PORT ?= 8791

# Every pio command names its environment. platformio.ini has two and no
# default, so a bare `pio run -t upload` flashes both, one after the other.

# Phony matters here: build/ is a real directory, and without this line
# `make build` would see it and report nothing to do.
.PHONY: help build flash flash-test setup-test erase watch sim check-port

help: ## List these commands
	@awk -F ':.*## ' '/^[a-z-]+:.*## / { printf "  make %-11s %s\n", $$1, $$2 }' $(MAKEFILE_LIST)

build: ## Compile only; the device isn't touched
	$(PIO) run -e stackchan

flash: check-port ## Compile and flash the device
	$(PIO) run -e stackchan -t upload

flash-test: check-port ## Flash the test build, which cycles canned readings
	$(PIO) run -e stackchan-test -t upload

setup-test: check-port ## Flash the setup experiment, to try on a phone
	$(PIO) run -e setup-test -t upload

erase: check-port ## Erase the token, PIN, and WiFi, to start setup over (asks first)
	@PIO="$(PIO)" scripts/erase.sh

watch: ## Show the serial log (Ctrl-C to quit)
	$(PIO) device monitor -e stackchan

sim: ## Serve the screen simulator (Ctrl-C to quit)
	@if lsof -nP -iTCP:$(SIM_PORT) -sTCP:LISTEN > /dev/null; then \
	  echo "Port $(SIM_PORT) is in use. Pick another: make sim SIM_PORT=8792"; \
	  exit 1; \
	fi
	@echo "Dashboard:  http://localhost:$(SIM_PORT)/dashboard.html"
	@echo "Storyboard: http://localhost:$(SIM_PORT)/storyboard.html"
	@echo "Screens:    http://localhost:$(SIM_PORT)/screens.html"
	@python3 tools/pages2js.py
	python3 -m http.server $(SIM_PORT) --directory docs/sim

# A monitor left running holds the serial port, and the upload then fails with
# "Invalid head of packet". Same check as scripts/upload.sh.
check-port:
	@if pgrep -f '(pio|platformio) device monitor' > /dev/null; then \
	  echo "The serial log is open in another window and is holding the port. Quit it (Ctrl-C), then try again."; \
	  exit 1; \
	fi
