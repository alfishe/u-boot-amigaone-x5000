/****************************************************************************
*
*                        BIOS emulator and interface
*                      to Realmode X86 Emulator Library
*
*  Copyright (C) 2007 Freescale Semiconductor, Inc.
*  Jason Jin <Jason.jin@freescale.com>
*
*               Copyright (C) 1996-1999 SciTech Software, Inc.
*
*  ========================================================================
*
*  Permission to use, copy, modify, distribute, and sell this software and
*  its documentation for any purpose is hereby granted without fee,
*  provided that the above copyright notice appear in all copies and that
*  both that copyright notice and this permission notice appear in
*  supporting documentation, and that the name of the authors not be used
*  in advertising or publicity pertaining to distribution of the software
*  without specific, written prior permission.  The authors makes no
*  representations about the suitability of this software for any purpose.
*  It is provided "as is" without express or implied warranty.
*
*  THE AUTHORS DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
*  INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN NO
*  EVENT SHALL THE AUTHORS BE LIABLE FOR ANY SPECIAL, INDIRECT OR
*  CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF
*  USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
*  OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
*  PERFORMANCE OF THIS SOFTWARE.
*
*  ========================================================================
*
* Language:     ANSI C
* Environment:  Any
* Developer:    Kendall Bennett
*
* Description:  Module implementing the BIOS specific functions.
*
*		Jason ported this file to u-boot to run the ATI video card
*		video BIOS.
*
****************************************************************************/

#define __io
#include <asm/io.h>
#include <common.h>
#include <malloc.h>
#include "biosemui.h"

/*----------------------------- Implementation ----------------------------*/

/****************************************************************************
PARAMETERS:
intno   - Interrupt number being serviced

REMARKS:
Handler for undefined interrupts.
****************************************************************************/
static void X86API undefined_intr(int intno)
{
	if (BE_rdw(intno * 4 + 2) == BIOS_SEG) {
		DB(printf("biosEmu: undefined interrupt %xh called!\n", intno);)
	} else
		X86EMU_prepareForInt(intno);
}

/****************************************************************************
PARAMETERS:
intno   - Interrupt number being serviced

REMARKS:
This function handles the default system BIOS Int 10h (the default is stored
in the Int 42h vector by the system BIOS at bootup). We only need to handle
a small number of special functions used by the BIOS during POST time.
****************************************************************************/
static void X86API int42(int intno)
{
	if (M.x86.R_AH == 0x12 && M.x86.R_BL == 0x32) {
		if (M.x86.R_AL == 0) {
			/* Enable CPU accesses to video memory */
			PM_outpb(0x3c2, PM_inpb(0x3cc) | (u8) 0x02);
			return;
		} else if (M.x86.R_AL == 1) {
			/* Disable CPU accesses to video memory */
			PM_outpb(0x3c2, PM_inpb(0x3cc) & (u8) ~ 0x02);
			return;
		}
#ifdef  DEBUG
		else {
			printf("int42: unknown function AH=0x12, BL=0x32, AL=%#02x\n",
			     M.x86.R_AL);
		}
#endif
	}
#ifdef  DEBUG
	else {
		printf("int42: unknown function AH=%#02x, AL=%#02x, BL=%#02x\n",
		     M.x86.R_AH, M.x86.R_AL, M.x86.R_BL);
	}
#endif
}

/****************************************************************************
PARAMETERS:
intno   - Interrupt number being serviced

REMARKS:
This function handles the default system BIOS Int 10h. If the POST code
has not yet re-vectored the Int 10h BIOS interrupt vector, we handle this
by simply calling the int42 interrupt handler above. Very early in the
BIOS POST process, the vector gets replaced and we simply let the real
mode interrupt handler process the interrupt.
****************************************************************************/
static void X86API int10(int intno)
{
	if (BE_rdw(intno * 4 + 2) == BIOS_SEG)
		int42(intno);
	else
		X86EMU_prepareForInt(intno);
}

/* Result codes returned by the PCI BIOS */

#define SUCCESSFUL          0x00
#define FUNC_NOT_SUPPORT    0x81
#define BAD_VENDOR_ID       0x83
#define DEVICE_NOT_FOUND    0x86
#define BAD_REGISTER_NUMBER 0x87
#define SET_FAILED          0x88
#define BUFFER_TOO_SMALL    0x89

/****************************************************************************
PARAMETERS:
intno   - Interrupt number being serviced

REMARKS:
This function handles the default Int 1Ah interrupt handler for the real
mode code, which provides support for the PCI BIOS functions. Since we only
want to allow the real mode BIOS code *only* see the PCI config space for
its own device, we only return information for the specific PCI config
space that we have passed in to the init function. This solves problems
when using the BIOS to warm boot a secondary adapter when there is an
identical adapter before it on the bus (some BIOS'es get confused in this
case).
****************************************************************************/
static void X86API int1A(int unused)
{
	u16 pciSlot;

#ifdef __KERNEL__
	u8 interface, subclass, baseclass;

	/* Initialise the PCI slot number */
	pciSlot = ((int)_BE_env.vgaInfo.bus << 8) |
	    ((int)_BE_env.vgaInfo.device << 3) | (int)_BE_env.vgaInfo.function;
#else
/* Fail if no PCI device information has been registered */
	if (!_BE_env.vgaInfo.pciInfo)
		return;

	pciSlot = (u16) (_BE_env.vgaInfo.pciInfo->slot.i >> 8);
#endif
	switch (M.x86.R_AX) {
	case 0xB101:		/* PCI bios present? */
		M.x86.R_AL = 0x00;	/* no config space/special cycle generation support */
		M.x86.R_EDX = 0x20494350;	/* " ICP" */
		M.x86.R_BX = 0x0210;	/* Version 2.10 */
		M.x86.R_CL = 0;	/* Max bus number in system */
		CLEAR_FLAG(F_CF);
		break;
	case 0xB102:		/* Find PCI device */
		M.x86.R_AH = DEVICE_NOT_FOUND;
#ifdef __KERNEL__
		if (M.x86.R_DX == _BE_env.vgaInfo.VendorID &&
		    M.x86.R_CX == _BE_env.vgaInfo.DeviceID && M.x86.R_SI == 0) {
#else
		if (M.x86.R_DX == _BE_env.vgaInfo.pciInfo->VendorID &&
		    M.x86.R_CX == _BE_env.vgaInfo.pciInfo->DeviceID &&
		    M.x86.R_SI == 0) {
#endif
			M.x86.R_AH = SUCCESSFUL;
			M.x86.R_BX = pciSlot;
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB103:		/* Find PCI class code */
		M.x86.R_AH = DEVICE_NOT_FOUND;
#ifdef __KERNEL__
		pci_read_config_byte(_BE_env.vgaInfo.pcidev, PCI_CLASS_PROG,
				     &interface);
		pci_read_config_byte(_BE_env.vgaInfo.pcidev, PCI_CLASS_DEVICE,
				     &subclass);
		pci_read_config_byte(_BE_env.vgaInfo.pcidev,
				     PCI_CLASS_DEVICE + 1, &baseclass);
		if (M.x86.R_CL == interface && M.x86.R_CH == subclass
		    && (u8) (M.x86.R_ECX >> 16) == baseclass) {
#else
		if (M.x86.R_CL == _BE_env.vgaInfo.pciInfo->Interface &&
		    M.x86.R_CH == _BE_env.vgaInfo.pciInfo->SubClass &&
		    (u8) (M.x86.R_ECX >> 16) ==
		    _BE_env.vgaInfo.pciInfo->BaseClass) {
#endif
			M.x86.R_AH = SUCCESSFUL;
			M.x86.R_BX = pciSlot;
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB108:		/* Read configuration byte */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_read_config_byte(_BE_env.vgaInfo.pcidev, M.x86.R_DI,
					     &M.x86.R_CL);
#else
			M.x86.R_CL =
			    (u8) PCI_accessReg(M.x86.R_DI, 0, PCI_READ_BYTE,
					       _BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB109:		/* Read configuration word */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_read_config_word(_BE_env.vgaInfo.pcidev, M.x86.R_DI,
					     &M.x86.R_CX);
#else
			M.x86.R_CX =
			    (u16) PCI_accessReg(M.x86.R_DI, 0, PCI_READ_WORD,
						_BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB10A:		/* Read configuration dword */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_read_config_dword(_BE_env.vgaInfo.pcidev,
					      M.x86.R_DI, &M.x86.R_ECX);
#else
			M.x86.R_ECX =
			    (u32) PCI_accessReg(M.x86.R_DI, 0, PCI_READ_DWORD,
						_BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB10B:		/* Write configuration byte */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_write_config_byte(_BE_env.vgaInfo.pcidev,
					      M.x86.R_DI, M.x86.R_CL);
#else
			PCI_accessReg(M.x86.R_DI, M.x86.R_CL, PCI_WRITE_BYTE,
				      _BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB10C:		/* Write configuration word */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_write_config_word(_BE_env.vgaInfo.pcidev,
					      M.x86.R_DI, M.x86.R_CX);
#else
			PCI_accessReg(M.x86.R_DI, M.x86.R_CX, PCI_WRITE_WORD,
				      _BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	case 0xB10D:		/* Write configuration dword */
		M.x86.R_AH = BAD_REGISTER_NUMBER;
		if (M.x86.R_BX == pciSlot) {
			M.x86.R_AH = SUCCESSFUL;
#ifdef __KERNEL__
			pci_write_config_dword(_BE_env.vgaInfo.pcidev,
					       M.x86.R_DI, M.x86.R_ECX);
#else
			PCI_accessReg(M.x86.R_DI, M.x86.R_ECX, PCI_WRITE_DWORD,
				      _BE_env.vgaInfo.pciInfo);
#endif
		}
		CONDITIONAL_SET_FLAG((M.x86.R_AH != SUCCESSFUL), F_CF);
		break;
	default:
		printf("biosEmu/bios.int1a: unknown function AX=%#04x\n",
		       M.x86.R_AX);
	}
}

/****************************************************************************
REMARKS:
This function initialises the BIOS emulation functions for the specific
PCI display device. We insulate the real mode BIOS from any other devices
on the bus, so that it will work correctly thinking that it is the only
device present on the bus (ie: avoiding any adapters present in from of
the device we are trying to control).
****************************************************************************/
#define BE_constLE_32(v)    ((((((v)&0xff00)>>8)|(((v)&0xff)<<8))<<16)|(((((v)&0xff000000)>>8)|(((v)&0x00ff0000)<<8))>>16))

void _BE_bios_init(u32 * intrTab)
{
	int i;
	X86EMU_intrFuncs bios_intr_tab[256];

	for (i = 0; i < 256; ++i) {
		intrTab[i] = BE_constLE_32(BIOS_SEG << 16);
		bios_intr_tab[i] = undefined_intr;
	}
	bios_intr_tab[0x10] = int10;
	bios_intr_tab[0x1A] = int1A;
	bios_intr_tab[0x42] = int42;
	bios_intr_tab[0x6D] = int10;
	X86EMU_setupIntrFuncs(bios_intr_tab);
}

/*
 * A-EON build: VESA mode set-up for the board's VGA console (called by
 * video_hw_init() in board/varisys/cyrus/cyrus.c), through the VBE 2.0
 * functions of the video BIOS run in the BIOS emulator.
 *
 *
 *
 * The real mode transfer buffer for the VBE calls is at 0000:2000.
 */
#define VESA_BUF_OFF	0x2000

/* VBE 2.0 mode information block (little endian, as the BIOS leaves it) */
typedef struct {
	u16 mode_attributes;		/* 0x00 */
	u8 win_a_attributes;		/* 0x02 */
	u8 win_b_attributes;		/* 0x03 */
	u16 win_granularity;		/* 0x04 */
	u16 win_size;			/* 0x06 */
	u16 win_a_segment;		/* 0x08 */
	u16 win_b_segment;		/* 0x0a */
	u32 win_func_ptr;		/* 0x0c */
	s16 bytes_per_scanline;		/* 0x10 */
	s16 x_resolution;		/* 0x12 */
	s16 y_resolution;		/* 0x14 */
	u8 x_char_size;			/* 0x16 */
	u8 y_char_size;			/* 0x17 */
	u8 number_of_planes;		/* 0x18 */
	u8 bits_per_pixel;		/* 0x19 */
	u8 number_of_banks;		/* 0x1a */
	u8 memory_model;		/* 0x1b */
	u8 bank_size;			/* 0x1c */
	u8 number_of_image_pages;	/* 0x1d */
	u8 reserved_page;		/* 0x1e */
	u8 red_mask_size;		/* 0x1f */
	u8 red_field_position;		/* 0x20 */
	u8 green_mask_size;		/* 0x21 */
	u8 green_field_position;	/* 0x22 */
	u8 blue_mask_size;		/* 0x23 */
	u8 blue_field_position;		/* 0x24 */
	u8 rsvd_mask_size;		/* 0x25 */
	u8 rsvd_field_position;		/* 0x26 */
	u8 direct_color_mode_info;	/* 0x27 */
	u32 phys_base_ptr;		/* 0x28 */
	u32 off_screen_mem_offset;	/* 0x2c */
	u16 off_screen_mem_size;	/* 0x30 */
} vbe_mode_info_t;

struct vesa_mode *fb_mode_info;

/* bits ones, shifted left by shift */
u16 vesa_mask(int bits, int shift)
{
	u16 mask = 0;

	while (bits--)
		mask = (mask << 1) | 1;
	if (shift)
		mask <<= shift;

	return mask;
}

void vesa_fill_mode(vbe_mode_info_t *mi, struct vesa_mode *vm)
{
	vm->phys_base = mi->phys_base_ptr;
	vm->x_res = mi->x_resolution;
	vm->y_res = mi->y_resolution;
	vm->bits_per_pixel = mi->bits_per_pixel;
	vm->bytes_per_line = mi->bytes_per_scanline;
	vm->red_mask = vesa_mask(mi->red_mask_size, 8 - mi->red_mask_size);
	vm->red_pos = mi->red_field_position;
	vm->green_mask = vesa_mask(mi->green_mask_size,
				   8 - mi->green_mask_size);
	vm->green_pos = mi->green_field_position;
	vm->blue_mask = vesa_mask(mi->blue_mask_size, 8 - mi->blue_mask_size);
	vm->blue_pos = mi->blue_field_position;
}

/* the mode information block to host byte order, in place */
void vesa_swap_mode_info(vbe_mode_info_t *mi)
{
	mi->mode_attributes = le16_to_cpu(mi->mode_attributes);
	mi->win_granularity = le16_to_cpu(mi->win_granularity);
	mi->win_size = le16_to_cpu(mi->win_size);
	mi->win_a_segment = le16_to_cpu(mi->win_a_segment);
	mi->win_b_segment = le16_to_cpu(mi->win_b_segment);
	mi->win_func_ptr = le32_to_cpu(mi->win_func_ptr);
	mi->bytes_per_scanline = le16_to_cpu(mi->bytes_per_scanline);
	mi->x_resolution = le16_to_cpu(mi->x_resolution);
	mi->y_resolution = le16_to_cpu(mi->y_resolution);
	mi->phys_base_ptr = le32_to_cpu(mi->phys_base_ptr);
	mi->off_screen_mem_offset = le32_to_cpu(mi->off_screen_mem_offset);
	mi->off_screen_mem_size = le16_to_cpu(mi->off_screen_mem_size);
}

/* VBE function 01h: mode information, left in the transfer buffer */
vbe_mode_info_t *vesa_get_mode_info(int mode)
{
	RMREGS regs;

	regs.x.ax = 0x4f01;
	regs.x.cx = mode;
	regs.e.esi = 0;
	regs.e.edi = VESA_BUF_OFF;
	BE_int86(0x10, &regs, &regs);

	return BE_mapRealPointer(0, VESA_BUF_OFF);
}

/*
 * A-EON: look the requested mode up in the mode list of the VBE controller
 * information, set it (linear frame buffer, display memory not cleared),
 * read the current mode back and return a summary of its mode information
 * (also left in fb_mode_info), or NULL on failure.
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 *
 */
struct vesa_mode *vesa_set_mode(int mode)
{
	u8 *mem = M.mem_base;
	vbe_mode_info_t *mi;
	u16 *modes;
	u32 sig, ptr;
	unsigned long ret;
	int found = 0;
	{
	{
	RMREGS regs_info;

	/* VBE function 00h: controller information */
	regs_info.x.ax = 0x4f00;
	regs_info.e.esi = 0;
	regs_info.e.edi = VESA_BUF_OFF;
	BE_int86(0x10, &regs_info, &regs_info);
	if (unlikely(regs_info.x.ax != 0x004f)) {
		printf("VESA call failed\n");
		goto fail;
	}

	sig = *(u32 *)(mem + VESA_BUF_OFF);
	if (sig != 0x56455341) {		/* "VESA" */
		printf("VESA mode list not found (%x)\n", sig);
		goto fail;
	}

	/*
	 * Far pointer to the mode list, offset 0x0e of the controller
	 * information block.
	 */
	ptr = le32_to_cpu(*(u32 *)(mem + VESA_BUF_OFF + 0x0e));
	modes = BE_mapRealPointer((u16)((ptr & 0xffff0000) >> 4),
				  ptr & 0xffff);

	for (; *modes != 0xffff; modes++) {
		if (le16_to_cpu(*modes) != (mode & 0x3ff))
			continue;

		printf("Found required VESA mode\n");
		found = 1;
		break;
	}
	}

	if (!found) {
		printf("Required VESA mode (%d) not found\n", mode);
		goto fail;
	}

	RMREGS regs_set, regs_get;

	/* VBE function 02h: set the mode, linear frame buffer, no clear */
	regs_set.x.ax = 0x4f02;
	regs_set.x.bx = mode | 0xc000;
	printf("About to set mode %d\n", mode);
	BE_int86(0x10, &regs_set, &regs_set);

	/* VBE function 03h: current mode */
	regs_get.x.ax = 0x4f03;
	printf("About to get mode\n");
	BE_int86(0x10, &regs_get, &regs_get);
	printf("Got mode %d (0x%x)\n", regs_get.x.bx, regs_get.x.bx);

	mi = vesa_get_mode_info(regs_get.x.bx);
	vesa_swap_mode_info(mi);
	fb_mode_info = malloc(sizeof(*fb_mode_info));
	if (fb_mode_info != NULL)
		goto fill;
	goto out;
fill:
	vesa_fill_mode(mi, fb_mode_info);
out:
	ret = (unsigned long)fb_mode_info;
	goto done;
	}
fail:
	ret = 0;
done:
	return (struct vesa_mode *)ret;
}
