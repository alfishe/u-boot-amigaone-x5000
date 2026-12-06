#
# SPDX-License-Identifier:	GPL-2.0+
#

# A-EON build: pci.o first
#
obj-$(CONFIG_PCI) += pci.o
obj-y	+= $(BOARD).o
# A-EON build: law.o and tlb.o before ddr.o
#
obj-y	+= law.o
obj-y	+= tlb.o
obj-y	+= ddr.o
obj-y	+= eth.o
