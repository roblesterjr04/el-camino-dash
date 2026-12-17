#ifndef PIC_CONFIG_H
#define PIC_CONFIG_H
// The PIC18F26Q83 slot cards' configuration bits, one copy for the app (pic_base.c) and the CAN bootloader
// (firmware/pic_boot): both builds put them in their .hex, and they must agree (tools/pic_fw.py checks).
// Include from exactly one .c file of a build.
#include <xc.h>

// Boots on the internal 64 MHz oscillator (always works), then pic_base_init switches to the crystal x4 PLL; the
// fail-safe monitor falls back to the internal one if the crystal stops.
#pragma config FEXTOSC = HS, RSTOSC = HFINTOSC_64MHZ, CLKOUTEN = OFF, PR1WAY = ON, CSWEN = ON
#pragma config FCMEN = ON, FCMENP = ON, FCMENS = OFF
#pragma config MCLRE = EXTMCLR, PWRTS = PWRT_OFF, MVECEN = OFF, IVT1WAY = ON, LPBOREN = OFF, BOREN = SBORDIS
#pragma config BORV = VBOR_2P85, ZCD = OFF, PPS1WAY = OFF, STVREN = ON, LVP = ON, XINST = OFF
#pragma config WDTCPS = WDTCPS_31, WDTE = ON, WDTCWS = WDTCWS_7, WDTCCS = SC
#pragma config BBEN = OFF, SAFEN = OFF, WRTAPP = OFF, WRTB = OFF, WRTC = OFF, WRTD = OFF, WRTSAF = OFF
#pragma config CP = OFF
// Unprogrammed, JTAG is on and takes RB3 (CANRX, as TDO) and RB5: it must be off.
#pragma config JTAGEN = OFF
#pragma config BPEN = OFF, BOOTPOR = OFF

#endif
