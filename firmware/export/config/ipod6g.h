/*
 * This config file is for iPod 6G / Classic
 */

#define IPOD_ARCH 1

/* For Rolo and boot loader */
#define MODEL_NUMBER 71

#define MODEL_NAME   "Apple iPod Classic/6G"

/* define this if you use an ATA controller */
#define CONFIG_STORAGE STORAGE(0, ATA)

#define STORAGE_NEEDS_BOUNCE_BUFFER

#define HAVE_ATA_DMA
#define ATA_MAX_UDMA 4
#define ATA_MAX_MWDMA 2

/* define this if the ATA controller and method of USB access support LBA48 */
#define HAVE_LBA48

/* Recording support removed for this DAP-only fork. */
/* #define HAVE_RECORDING */
//#define HAVE_AGC
//#define HAVE_HISTOGRAM

/* Define bitmask of input sources - recordable bitmask can be defined
   explicitly if different */
#define INPUT_SRC_CAPS (SRC_CAP_MIC | SRC_CAP_LINEIN)

/* define the bitmask of hardware sample rates */
#define HW_SAMPR_CAPS   (SAMPR_CAP_44 | SAMPR_CAP_22 | SAMPR_CAP_11 \
                       | SAMPR_CAP_48 | SAMPR_CAP_24 | SAMPR_CAP_12 \
                       | SAMPR_CAP_32 | SAMPR_CAP_16 | SAMPR_CAP_8)

/* define the bitmask of recording sample rates */
#define REC_SAMPR_CAPS  (SAMPR_CAP_44 | SAMPR_CAP_22 | SAMPR_CAP_11 \
                       | SAMPR_CAP_48 | SAMPR_CAP_24 | SAMPR_CAP_12 \
                       | SAMPR_CAP_32 | SAMPR_CAP_16 | SAMPR_CAP_8)




/* define this if you can flip your LCD */
//#define HAVE_LCD_FLIP

/* define this if you have a colour LCD */
#define HAVE_LCD_COLOR

/* define this if you want album art for this target */
#define HAVE_ALBUMART

/* define this to enable bitmap scaling */
#define HAVE_BMP_SCALING

/* define this to enable JPEG decoding */
#define HAVE_JPEG

/* S5L8702 hardware decoders: H.264 on VPU-B, MPEG-4 Part 2 on the block
 * at 0x39600000; the display compositor at 0x38900000 scales, converts and
 * shows their pictures. The CPU decodes the MPEG-4 the block does not
 * take, and the simulator everything. */
#ifndef SIMULATOR
#define HAVE_HW_VIDEO_DECODER (VIDEO_H264 | VIDEO_MPEG4)
#define HAVE_SW_VIDEO_DECODER (VIDEO_H263 | VIDEO_MPEG4_ASP)
#define HAVE_HW_VIDEO_DISPLAY
#else
#define HAVE_SW_VIDEO_DECODER (VIDEO_H264 | VIDEO_MPEG4 | VIDEO_H263 | \
                               VIDEO_MPEG4_ASP)
#endif

/* define this if you can invert the colours on your LCD */
//#define HAVE_LCD_INVERT

/* define this if you have access to the quickscreen */
#define HAVE_QUICKSCREEN

/* define this if you would like tagcache to build on this target */
#define HAVE_TAGCACHE

/* define this if the unit uses a scrollwheel for navigation */
#define HAVE_SCROLLWHEEL
#define HAVE_WHEEL_ACCELERATION
#define WHEEL_ACCEL_START 270
#define WHEEL_ACCELERATION 3

/* Define this if you can detect headphones */
#define HAVE_HEADPHONE_DETECTION

/* LCD dimensions */
#define LCD_WIDTH  320
#define LCD_HEIGHT 240
/* sqrt(320^2 + 240^2) / 2.5 = 160.0 */
#define LCD_DPI 160
#define LCD_DEPTH  16   /* pseudo 262.144 colors */
#define LCD_PIXELFORMAT RGB565 /* rgb565 */

/* Define this if the LCD can shut down */
#define HAVE_LCD_SHUTDOWN

/* Define this if your LCD can be enabled/disabled */
#define HAVE_LCD_ENABLE

/* Define this if the target supports composite video output. NTSC only, so
 * no HAVE_VIDEOOUT_STANDARD. */
#define HAVE_COMPOSITE_VIDEO_OUT

/* Define this if your LCD can be put to sleep. HAVE_LCD_ENABLE
   should be defined as well. */
#ifndef BOOTLOADER
#define HAVE_LCD_SLEEP
#define HAVE_LCD_SLEEP_SETTING
/* Screen Colour: Night and Black and White (lcd-colour.h) */
#define HAVE_LCD_COLOUR_MODE
#endif

#define CONFIG_KEYPAD IPOD_4G_PAD

/* Define this to have CPU boosted while scrolling in the UI */
#define HAVE_GUI_BOOST

#define AB_REPEAT_ENABLE
#define ACTION_WPSAB_SINGLE ACTION_WPS_BROWSE

/* define this if you have a disk storage, i.e. something
   that needs spinups and can cause skips when shaked */
#define HAVE_DISK_STORAGE

/* Define this to enable morse code input */
#define HAVE_MORSE_INPUT




/* define this if you have a real-time clock */
#define CONFIG_RTC RTC_NANO2G

/* Define if the device can wake from an RTC alarm */
//#define HAVE_RTC_ALARM

#define CONFIG_LCD LCD_IPOD6GNANO3G4G

/* Define the type of audio codec */
#define HAVE_CS42L55

#define HAVE_PCM_DMA_ADDRESS

/* Define this for LCD backlight available */
#define HAVE_BACKLIGHT
#define HAVE_BACKLIGHT_BRIGHTNESS

/* Define this if you have a software controlled poweroff */
#define HAVE_SW_POWEROFF

#ifndef BOOTLOADER
/* Idle, a held Play and the Sleep Timer sleep instead of powering off
   (idle_sleep.c) */
#define HAVE_IDLE_SLEEP
#ifndef SIMULATOR
/* The CS42L55 in PDN_CODEC while asleep with no PCM (cs42l55-standby.c) */
#define HAVE_DAC_STANDBY
/* Asleep with all done and on battery, the S5L8702 stops on the PMU's
   32 kHz clock with SDRAM in self-refresh, as Apple's firmware sleeps
   (sleep32.h) */
#define HAVE_SLEEP_32KHZ
/* its wakes set the battery's reading from their own (idle_sleep.c) */
#define HAVE_RESET_BATTERY_FILTER
#endif
#endif

/* Buffer for plugins and codecs. */
#define PLUGIN_BUFFER_SIZE  0x300000 /* 3 MiB */
#define CODEC_SIZE          0x100000 /* 1 MiB */

/* 6g has a standard battery of 550mAh, except for the thick 6g (2007 160gb)
 * which has a standard battery of 850mAh.
 *
 * It's possible to buy 3rd party batteries up to 3000mAh.
 */
#define BATTERY_CAPACITY_DEFAULT 550 /* default battery capacity */
#define BATTERY_CAPACITY_MIN     300 /* min. capacity selectable */
#define BATTERY_CAPACITY_MAX     3000 /* max. capacity selectable */
#define BATTERY_CAPACITY_INC      10 /* capacity increment */


#define CONFIG_BATTERY_MEASURE VOLTAGE_MEASURE

/* Hardware controlled charging with monitoring */
#define CONFIG_CHARGING CHARGING_MONITOR

/* define current usage levels */
#define CURRENT_NORMAL     18  /* playback @48MHz clock, backlight off */
#define CURRENT_BACKLIGHT  23  /* maximum brightness */
#define CURRENT_RECORD      2  /* FIXME: placeholder value */

/* define this if the unit can be powered or charged via USB */
#define HAVE_USB_POWER

/* Define this if your LCD can set contrast */
//#define HAVE_LCD_CONTRAST

/* Define Apple remote tuner */
//#define CONFIG_TUNER IPOD_REMOTE_TUNER
//#define HAVE_RDS_CAP
//#define CONFIG_RDS RDS_CFG_PUSH

/* The exact type of CPU */
#define CONFIG_CPU S5L8702

/* I2C interface */
#define CONFIG_I2C I2C_S5L8702

#define HAVE_USB_CHARGING_ENABLE

/* The size of the flash ROM */
#define FLASH_SIZE 0x100000

/* Define this to the CPU frequency */
#define CPU_FREQ        216000000

/* define this if the hardware can be powered off while charging */
#define HAVE_POWEROFF_WHILE_CHARGING

/* Define this if you can read an absolute wheel position */
#define HAVE_WHEEL_POSITION

#define HAVE_ATA_SMART

/* define this if the device has larger sectors when accessed via USB */
#define MAX_VIRT_SECTOR_SIZE 4096

/* If we have no valid paritions, advertise this as our sector size */
#define DEFAULT_VIRT_SECTOR_SIZE 4096

/* This is the minimum access size for the device, even if it's larger than the logical sector size */
#define MAX_PHYS_SECTOR_SIZE 4096

/* define this if we want to support 512n and 4Kn drives */
#define MAX_VARIABLE_LOG_SECTOR 4096

#define HAVE_HARDWARE_CLICK

/* Define this if you have adjustable CPU frequency */
#define HAVE_ADJUSTABLE_CPU_FREQ

#define BOOTFILE_EXT "ipod"
#define BOOTFILE "rockbox." BOOTFILE_EXT

/* Define this for FM radio input available */
#define HAVE_FMRADIO_IN

/** Port-specific settings **/

#if 0
/* Main LCD contrast range and defaults */
#define MIN_CONTRAST_SETTING        1
#define MAX_CONTRAST_SETTING        30
#define DEFAULT_CONTRAST_SETTING    19 /* Match boot contrast */
#endif

/* Main LCD backlight brightness range and defaults */
#define MIN_BRIGHTNESS_SETTING      1
#define MAX_BRIGHTNESS_SETTING      0x3f
#define DEFAULT_BRIGHTNESS_SETTING  0x20

/* USB defines */
#define CONFIG_USBOTG USBOTG_DESIGNWARE
#define USB_DW_CLOCK 0
#define USB_DW_TURNAROUND 5
/* logf() over USB serial (http://www.rockbox.org/wiki/PortalPlayerUsb) */
//#define USB_ENABLE_SERIAL
#define HAVE_USBSTACK
#define HAVE_USB_HID_MOUSE
#define USB_VENDOR_ID 0x05AC
#define USB_PRODUCT_ID 0x1261
/* A dock's track info parses tags on the usb thread, with a 501-byte value
 * buffer on the stack. */
#ifndef BOOTLOADER
#define USB_EXTRA_STACK 0x400
#endif
/* While the USB sound card is on. iTunes' Apple Mobile Device driver claims
 * 0x1261 by hardware ID, outranking Windows' composite driver, and passes on
 * only the disk interface -- so Windows never sees the audio function. The
 * 5G's ID is not in its list. */
#define USB_PRODUCT_ID_AUDIO 0x1209
#define USB_DEVBSS_ATTR __attribute__((aligned(32)))
#define HAVE_BOOTLOADER_USB_MODE
#ifdef BOOTLOADER
#define USBPOWER_BTN_IGNORE (~0)
#endif

#define USB_READ_BUFFER_SIZE (1024*24)

#ifndef BOOTLOADER
/* USB stopped as Apple's firmware for the iPod classic (2.0.5) stops it, from
   RockWheel (ssarkisy/RockWheel), commit 9263764a6: the controller reset off
   the bus before its clocks go off (usb-designware.c), and the PHY powered
   down whole with its clock running (usb-s5l8702.c) */
#define USB_DW_RESET_AT_EXIT
#endif

/* Serial */
#ifdef BOOTLOADER
#if 0 /* Enable/disable LOGF_SERIAL for bootloader */
#define HAVE_SERIAL
#define ROCKBOX_HAS_LOGF
#define LOGF_SERIAL
#endif
#else /* !BOOTLOADER */
#define HAVE_SERIAL
/* Disable iAP when LOGF_SERIAL is enabled to avoid conflicts */
#ifndef LOGF_SERIAL
#define IPOD_ACCESSORY_PROTOCOL
#endif
/* Inline earphone remote, decoded by the jack "Mikey" controller */
#define HAVE_MIKEY_REMOTE
/* One thread each for the iAP serial link and the remote's poller, and two
 * for the USB network's thread and its web worker, which hold one only
 * while the network is in use. Short by one and create_thread() returns
 * NULL, which neither caller checks -- the feature is then simply absent. */
#if defined(IPOD_ACCESSORY_PROTOCOL) && defined(HAVE_MIKEY_REMOTE)
#define TARGET_EXTRA_THREADS 4
#else
#define TARGET_EXTRA_THREADS 3
#endif
#endif

/* Define this if you can switch on/off the accessory power supply */
#define HAVE_ACCESSORY_SUPPLY

/* Define this, if you can switch on/off the lineout */
#define HAVE_LINEOUT_POWEROFF

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY
