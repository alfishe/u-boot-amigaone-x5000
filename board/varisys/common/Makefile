#
# (C) Copyright 2006
# Wolfgang Denk, DENX Software Engineering, wd@denx.de.
#
# SPDX-License-Identifier:	GPL-2.0+
#

MINIMAL=

ifdef CONFIG_SPL_BUILD
ifdef CONFIG_SPL_INIT_MINIMAL
MINIMAL=y
endif
endif

ifdef MINIMAL
# necessary to create built-in.o
obj- := __dummy__.o
else
ifndef CONFIG_SPL_BUILD
# X5000: fdt_set_phy_handle() for cyrus/eth.c
obj-$(CONFIG_FMAN_ENET)	+= ../../freescale/common/fman.o
obj-$(CONFIG_ID_EEPROM)	+= sys_eeprom.o
endif
endif
