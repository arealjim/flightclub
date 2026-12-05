# Flight Club for Playdate — build with the Playdate SDK (3.x)
#   make            simulator + device build -> FlightClub.pdx
#   make simulator  simulator only
#   make device     device only
#   make test       headless model tests on the host (no SDK needed)
HEAP_SIZE      = 8388208
STACK_SIZE     = 61800

PRODUCT = FlightClub.pdx

SDK = ${PLAYDATE_SDK_PATH}
ifeq ($(SDK),)
	SDK = $(shell egrep '^\s*SDKRoot' ~/.Playdate/config | head -n 1 | cut -c9-)
endif

VPATH += src
SRC = src/main.c src/sim.c src/render.c
UINCDIR =
UASRC =
UDEFS = -O2
UADEFS =
ULIBDIR =
ULIBS =

ifneq ($(MAKECMDGOALS),test)
ifeq ($(SDK),)
$(error SDK path not found; set ENV value PLAYDATE_SDK_PATH)
endif
include $(SDK)/C_API/buildsupport/common.mk
endif

.PHONY: test
test:
	$(CC) -O2 -Wall -Wextra -std=c99 -o build-test tests/sim_test.c src/sim.c -lm
	./build-test
