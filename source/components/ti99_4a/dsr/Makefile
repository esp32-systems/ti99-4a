# *******************************************************************************************
#
#       Makes ti4_dsr.c from dsr.asm. It is only needed when dsr.asm is changed.
#
# *******************************************************************************************

SCRIPTS = ../../../scripts
BUILD = ../../../../build

all:
	$(MAKE) -C $(SCRIPTS)/as9995 --no-print-directory
	$(BUILD)/as9995 -o $(BUILD)/dsr.bin -a '>4000=0' dsr.asm
	python3 makedsr.py $(BUILD)/dsr.bin ../src/ti4_dsr.c

.PHONY: all
