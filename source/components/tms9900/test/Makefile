# *******************************************************************************************
#
#       The TMS9900, checked on the PC. It needs a C compiler and Python, and no ROMs.
#
#       make        : runs the checks (tests.py), printing each failure and a total.
#
# *******************************************************************************************

LIB = ../..
BUILD = build

all: $(BUILD)/harness
	$(MAKE) -C ../../../scripts/as9995 --no-print-directory
	python3 tests.py $(BUILD)

$(BUILD)/harness: harness.c ../src/tms9900.c ../include/cpu_execute.h ../include/tms9900_module.h
	mkdir -p $(BUILD)
	cc -O2 -Wall -Werror -DRUNTIME -I$(LIB)/../shared/systems/common/include -I$(LIB)/../shared/systems/display/include -I../include harness.c ../src/tms9900.c -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
