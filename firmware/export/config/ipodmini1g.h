/*
 * This config file is for the Apple iPod Mini (1st Gen)
 */

#define IPOD_ARCH 1

#define MODEL_NAME   "Apple iPod Mini 1g"

/* For Rolo and boot loader */
#define MODEL_NUMBER 9

/* define this if you use an ATA controller */
#define CONFIG_STORAGE STORAGE(0, ATA)

/*define this if the ATA controller and method of USB access support LBA48 */
#define HAVE_LBA48

/* Recording support removed for this DAP-only fork. */
/*#define HAVE_RECORDING*/

#define INPUT_SRC_CAPS (SRC_CAP_FMRADIO)

/* define the bitmask of hardware sample rates */
#define HW_SAMPR_CAPS   (/*SAMPR_CAP_96 | SAMPR_CAP_88 |*/ SAMPR_CAP_48 | \
                         SAMPR_CAP_44 | SAMPR_CAP_32 | SAMPR_CAP_8)

/* define the bitmask of recording sample rates
#define REC_SAMPR_CAPS  (SAMPR_CAP_96 | SAMPR_CAP_88 | SAMPR_CAP_48 | \
                         SAMPR_CAP_44 | SAMPR_CAP_32 | SAMPR_CAP_8) */

/* define this if you want album art for this target */
#define HAVE_ALBUMART

/* define this to enable bitmap scaling */
#define HAVE_BMP_SCALING

/* define this to enable JPEG decoding */
#define HAVE_JPEG

/* define this if you can invert the colours on your LCD */
#define HAVE_LCD_INVERT

/* define this if the LCD needs to be shutdown */
#define HAVE_LCD_SHUTDOWN

/* The panel's standby, through lcd_enable(): asleep (HAVE_IDLE_SLEEP_LCD) */
#ifndef BOOTLOADER
#define HAVE_LCD_ENABLE
#endif

/* define this if you have access to the quickscreen */
#define HAVE_QUICKSCREEN

/* define this if you would like tagcache to build on this target */
#define HAVE_TAGCACHE

/* LCD dimensions */
#define LCD_WIDTH  138
#define LCD_HEIGHT 110
/* sqrt(138^2 + 110^2) / 1.7 = 105.7 */
#define LCD_DPI 106
#ifdef BOOTLOADER
#define LCD_DEPTH  2   /* 4 colours - 2bpp */
#define LCD_PIXELFORMAT HORIZONTAL_PACKING
#else
/* The application draws in RGB565 like the colour iPods, and
 * lcd_update_rect() converts each rectangle to the panel's four greys on its
 * way out (drivers/lcd-shadow-grey.c). */
#define HAVE_LCD_COLOR
#define HAVE_LCD_SHADOW_GREY
#define LCD_DEPTH  16
#define LCD_PIXELFORMAT RGB565
#endif

/* Display colours, for screenshots and sim (0xRRGGBB) */
#define LCD_DARKCOLOR       0x000000
#define LCD_BRIGHTCOLOR     0x648764
#define LCD_BL_DARKCOLOR    0x000000
#define LCD_BL_BRIGHTCOLOR  0xdfd8ff

#define HAVE_LCD_CONTRAST

/* LCD contrast */
#define MIN_CONTRAST_SETTING        5
#define MAX_CONTRAST_SETTING        63
#define DEFAULT_CONTRAST_SETTING    40 /* Match boot contrast */

/* define this if you can flip your LCD */
#define HAVE_LCD_FLIP

#define CONFIG_KEYPAD IPOD_4G_PAD

/* Define this to have CPU boosted while scrolling in the UI */
#define HAVE_GUI_BOOST

#define HAVE_SCROLLWHEEL
/* define to activate advanced wheel acceleration code */
#define HAVE_WHEEL_ACCELERATION
/* define from which rotation speed [degree/sec] on the acceleration starts */
#define WHEEL_ACCEL_START 360
/* define type of acceleration (1 = ^2, 2 = ^3, 3 = ^4) */
#define WHEEL_ACCELERATION 1

/* Define this to enable morse code input */
#define HAVE_MORSE_INPUT




/* define this if you have a real-time clock */
#define CONFIG_RTC RTC_PCF50605

/* RTC wake-up alarm -- disabled for this fork (matches ipodvideo.h). */
/*#define HAVE_RTC_ALARM*/

/* Define this if you can switch on/off the accessory power supply */
#define HAVE_ACCESSORY_SUPPLY

/* Define this if you have a software controlled poweroff */
#define HAVE_SW_POWEROFF

#ifndef BOOTLOADER
/* Idle, a held Play and the Sleep Timer sleep instead of powering off
   (idle_sleep.c) */
#define HAVE_IDLE_SLEEP
#ifndef SIMULATOR
/* The WM8731's DACs and outputs off and its clock stopped while asleep with
   no PCM (wm8731-standby.c) */
#define HAVE_DAC_STANDBY
/* The panel reads without its light, so asleep it goes to standby with the
   light (backlight.c) */
#define HAVE_IDLE_SLEEP_LCD
/* Unboosted at 24 MHz from the crystal while asleep on battery, as the
   Video is with its screen asleep */
#define HAVE_IDLE_SLEEP_CPU_IDLE
/* Asleep with all done and on battery, the PP5020 stops on its 32 kHz clock
   with SDRAM in self-refresh, as Apple's firmware sleeps (sleep32.h) */
#define HAVE_SLEEP_32KHZ
/* its wakes set the battery's reading from their own (idle_sleep.c) */
#define HAVE_RESET_BATTERY_FILTER
#endif
#endif

/* The number of bytes reserved for loadable codecs */
#define CODEC_SIZE 0x100000

/* The app buffer (app_buffer.h), still under the plugins' name: 1 MiB, where
 * upstream has 512 KiB, for Album Covers' cache and the screens that borrow it */
#define PLUGIN_BUFFER_SIZE 0x100000

/* Define this if you have the WM8721 audio codec */
#define HAVE_WM8731

/* WM8721 has no tone controls, so we use the software ones */
#define HAVE_SW_TONE_CONTROLS

#define AB_REPEAT_ENABLE
#define ACTION_WPSAB_SINGLE ACTION_WPS_BROWSE

/* define this if you have a disk storage, i.e. something
   that needs spinups and can cause skips when shaked */
#define HAVE_DISK_STORAGE

/* Define this for LCD backlight available */
#define HAVE_BACKLIGHT

/* We can fade the backlight by using PWM */
#define CONFIG_BACKLIGHT_FADING BACKLIGHT_FADING_PWM

#ifndef BOOTLOADER
/* The light is one GPIO, on or off: its level is the fade's PWM held at a
   duty (backlight.c). MAX is full, the light as it is with no PWM. */
#define HAVE_BACKLIGHT_BRIGHTNESS
#define HAVE_BACKLIGHT_PWM_BRIGHTNESS
#define MIN_BRIGHTNESS_SETTING      1
#define MAX_BRIGHTNESS_SETTING      16
#define DEFAULT_BRIGHTNESS_SETTING  16
#endif

/* Define this if you can detect headphones */
#define HAVE_HEADPHONE_DETECTION

#define BATTERY_CAPACITY_DEFAULT 400 /* default battery capacity */
#define BATTERY_CAPACITY_MIN     400 /* min. capacity selectable */
#define BATTERY_CAPACITY_MAX    1500 /* max. capacity selectable */
#define BATTERY_CAPACITY_INC      10 /* capacity increment */


#define CONFIG_BATTERY_MEASURE VOLTAGE_MEASURE

/* define current usage levels */
#define CURRENT_NORMAL     50  /* PP5024 uses ~40mA, so add some for disk */
#define CURRENT_BACKLIGHT  20  /* FIXME: This needs to be measured */
#define CURRENT_RECORD    110  /* FIXME: Needs to be measured */

/* Hardware controlled charging? */
#define CONFIG_CHARGING CHARGING_MONITOR

/* define this if the unit can be powered or charged via USB */
#define HAVE_USB_POWER

/* define this if the unit can have USB charging disabled by user -
:Qa
 * if USB/MAIN power is discernable and hardware doesn't compel charging */
#define HAVE_USB_CHARGING_ENABLE
#define TARGET_USB_CHARGING_DEFAULT USB_CHARGING_FORCE

/* Apple remote tuner accessory support -- disabled for this fork (matches
 * ipodvideo.h): apps-ipod has no radio screen. */
/*#define CONFIG_TUNER IPOD_REMOTE_TUNER*/
/*#define HAVE_RDS_CAP*/
/*#define CONFIG_RDS RDS_CFG_PUSH*/

/* Define this if you have a PortalPlayer PP5020 */
#define CONFIG_CPU PP5020

/* Define this if you want to use the PP5020 i2c interface */
#define CONFIG_I2C I2C_PP5020

/* We're able to shut off power to the HDD */
#define HAVE_ATA_POWER_OFF

/* Turn on SMART support */
#define HAVE_ATA_SMART

/* define this if the hardware can be powered off while charging */
//#define HAVE_POWEROFF_WHILE_CHARGING

/* The start address index for ROM builds */
#define ROM_START 0x00000000

/* The size of the flash ROM */
#define FLASH_SIZE 0x100000

/* Define this to the CPU frequency */
#define CPU_FREQ      11289600

#define CONFIG_LCD LCD_IPODMINI

/* USB On-the-go */
#define CONFIG_USBOTG USBOTG_ARC

/* enable these for the experimental usb stack */
#define HAVE_USBSTACK
#define USB_VENDOR_ID 0x05ac
#define USB_PRODUCT_ID 0x1205
#define HAVE_USB_HID_MOUSE
/* A dock's track info parses tags on the usb thread, with a 501-byte value
 * buffer on the stack. */
#ifndef BOOTLOADER
#define USB_EXTRA_STACK 0x400
#endif

/* A plug or unplug counts after 0.4 s without a change, as in Apple's
   firmware: a shorter dip of the supply ends no connection
   (usb-fw-pp502x.c) */
#define USB_DEBOUNCE_POLL (400*HZ/1000)

/* Define this if you have adjustable CPU frequency */
#define HAVE_ADJUSTABLE_CPU_FREQ

#define HAVE_HARDWARE_CLICK

/* The equalizer's worker on the COP, and one for a codec's run there, as on
 * the 5G; and two for the USB network's thread and its web worker, which
 * hold one only while the network is in use. 160 bytes of core IRAM each. */
#ifndef BOOTLOADER
#define TARGET_EXTRA_THREADS 4
#endif

#define BOOTFILE_EXT "ipod"
#define BOOTFILE "rockbox." BOOTFILE_EXT

#define ICODE_ATTR_TREMOR_NOT_MDCT

/* The PP5020's codec IRAM is 48 KB, against the PP5022's 80: ALAC's output
 * buffers and its assembly fill it, so its C decodes from DRAM. */
#define ICODE_ATTR_ALAC

#define IPOD_ACCESSORY_PROTOCOL
#define HAVE_IAP_MULTIPORT
#define HAVE_SERIAL

/* The RGB565 framebuffer is 30 KB, past core IRAM's spare */
/*#define IRAM_LCDFRAMEBUFFER IBSS_ATTR*/


/* DMA is used only for reading on PP502x because although reads are ~8x faster
 * writes appear to be ~25% slower.
 */
#ifndef BOOTLOADER
#define HAVE_ATA_DMA
#endif

/* Define this if a programmable hotkey is mapped */
#define HAVE_HOTKEY
