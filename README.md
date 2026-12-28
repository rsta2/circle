Circle
======

Overview
--------

Circle is a C++ bare metal programming environment for the Raspberry Pi. It should be usable on most existing models (see "Support Status" below). Circle provides several ready-tested [C++ classes](doc/classes.txt) and [add-on libraries](addon/README), which can be used to control different hardware features of the Raspberry Pi. Together with Circle there are delivered several [sample programs](sample/README), which demonstrate the use of its classes. Circle can be used to create 32-bit or 64-bit bare metal applications.

Circle includes bigger (optional) third-party C-libraries for specific purposes in addon/ now. This is the reason why GitHub rates the project as a C-language-project. The main Circle libraries are written in C++ using classes instead. That's why it is called a C++ programming environment.

Disclaimer
----------

Circle is a free open-source project created by makers for makers. Because it targets bare-metal systems and is developed without formal QA or access to every hardware variant, it may not work as expected in all environments.

- **No warranty:** Circle is provided "as is" without any express or implied warranties, including merchantability, fitness for a particular purpose, or noninfringement.
- **Limited testing:** Contributors and maintainers test to the best of their ability but do not operate a dedicated testing department and cannot validate Circle on every device, bootloader version, or model revision.
- **User responsibility:** If you integrate Circle into a project - especially a commercial product (not recommended) - you are responsible for thoroughly testing the software in your target environment and for any consequences of its use.
- **Source-only distribution:** We publish Circle only as source code; no official binary releases are provided.
- **Risk acknowledgement:** By using Circle you acknowledge the residual risks associated with bare-metal development and accept responsibility for verifying suitability and safety for your use case.

The 52nd Step
-------------

New features in this release:

* Full-speed USB Audio Class version 1 playback and recording gadget with *sample/45-usbaudiogadget* and *test/uac1-gadget-simplex* and *test/uac1-gadget-duplex*. See [doc/usb-audio-gadget.md](doc/usb-audio-gadget.md).
* Support HDMI audio via HDMI1 connector on Raspberry Pi 4 and 5, enable with `sounddev=sndhdmi1` in *sample/34-sounddevices*. `CBCMFrameBuffer::GetDisplayPort()` returns the attached display port.
* Support MXL-86110 PHY with the MACB/GEM driver of Raspberry Pi 5 hardware revision 1.7 (not tested).
* Support Embedded MMC on Compute Module 5.
* Class `CNTPDaemon` can optionally use a NTP server, which is provided via DHCP.
* Support WLAN via Redbear IOT pHAT, enable with system option `USE_REDBEAR_IOT`.
* Support RoboPeak USB display, enable with system option `USE_USB_ROBOPEAK`.
* Support AR1100 touchscreen controller in USB Digitizer mode.
* Support display mirroring and SPI speed setting in the XPT2046 touchscreen driver.
* Support USB MIDI for Roland MC-101.
* Support USB audio devices with `SoundFormatSigned24_32` hardware format. Before only `SoundFormatSigned24` was supported. The discovered hardware format is returned by the new method `CUSBSoundBaseDevice::GetHWFormat()`.
* With the new static `CUSBDeviceFactory::SetUserFactory()` and `CUSBDevice::SetGetUserConfigurationHandler()` an application can add USB device drivers, without patching the Circle USB library code.

The deprecated character display drivers in *addon/display/* have been removed. You must explicitly use the class `CTerminalDevice` now to use the terminal mode on dot-matrix displays.

The LVGL submodule in *addon/lvgl/lvgl/* is supported in v9.6.0 now.

The recommended firmware version, which is downloaded in *boot/*, has been updated.

Important fixes:

* Allow only one active split transaction on Raspberry Pi 1-3 and Zero, when there is a full-speed or single-TT hub involved.
* The computing of the memory size for Raspberry Pis with 3 GB RAM and with over 4 GB RAM was wrong.
* USB devices without a supported function are managed now. Before its device driver was unloaded, which triggered a new attach process in plug-and-play mode.
* Prioritize USB HID Digitizer over Mouse usage. A device, which provides both usages is accessed as touchscreen now.
* Send an USB `GET_REPORT` request to some touchscreen devices (e.g. KeDei 7", ILITEK TP 7" and 8"), which need it to work.
* A mouse wheel has been detected in the USB mouse driver, even when there was no wheel, because of a missing member variable initialization. This might have triggered a failed assertion.
* The access to sound samples of `SoundFormatSigned24` with 3 bytes size was causing problems.
* Rounding the clock divider in the EMMC SD card driver could have exceeded the maximum clock frequency.
* The SWD loader for the Raspberry Pi Pico in *addon/pico/* has been improved with a number of fixes.
* The `.tbss` segment is directly placed after `.tdata`. This is required by the new [circle-v3d](https://github.com/mmoroca/circle-v3d) library.

There are many more mostly AI-assisted fixes especially for the USB gadget library (but not only), which are listed in the comment of the [release tag](https://github.com/rsta2/circle/releases/tag/Step52).

Features
--------

> Only the features with a "x" or other info are currently supported on the Raspberry Pi 5.

Circle supports the following features:

| Group                 | Features                                            | Raspberry Pi 5 |
|-----------------------|-----------------------------------------------------|----------------|
| C++ build environment | AArch32 and AArch64 support                         | AArch64 only   |
|                       | Basic library functions (e.g. new and delete)       | x              |
|                       | Enables all CPU caches using the MMU                | x              |
|                       | Interrupt support (IRQ and FIQ)                     | IRQ only       |
|                       | Multi-core support (Raspberry Pi 2, 3 and 4)        | x              |
|                       | Cooperative non-preemptive scheduler                | x              |
|                       | CPU clock rate management                           | x              |
|                       | Clang/LLVM support (experimental)                   | x              |
|                       |                                                     |                |
| Debug support         | Kernel logging to screen, UART and/or syslog server | x              |
|                       | C-assertions with stack trace                       | x              |
|                       | Hardware exception handler with stack trace         | x              |
|                       | GDB support using rpi_stub (Raspberry Pi 2 and 3)   |                |
|                       | Serial bootloader (by David Welch) included         | x              |
|                       | Software profiling support (single-core)            | x              |
|                       | QEMU support                                        |                |
|                       | Kernel Address Sanitizer support                    | x              |
|                       |                                                     |                |
| SoC devices           | GPIO pins (with interrupt, Act LED) and clocks      | x              |
|                       | Frame buffer (screen driver with escape sequences)  | limited        |
|                       | UART(s) (Polling and interrupt driver)              | x              |
|                       | System timer (with kernel timers)                   | x              |
|                       | Platform DMA controller                             | DMA40 only     |
|                       | RP1 platform DMA controller (Raspberry Pi 5 only)   | x              |
|                       | EMMC SD card interface driver                       | x              |
|                       | SDHOST SD card interface driver (Raspberry Pi 1-3)  |                |
|                       | PWM output (2 channels)                             | 4 channels     |
|                       | PWM sound output (on headphone jack)                | with adapter   |
|                       | I2C master(s) and slave                             | masters only   |
|                       | SPI0 master (Polling and DMA driver)                | x              |
|                       | SPI1 auxiliary master (Polling)                     |                |
|                       | SPI3-6 masters of Raspberry Pi 4 (Polling)          | SPI1-3 and 5   |
|                       | SMI master                                          |                |
|                       | I2S sound output and input                          | x              |
|                       | HDMI sound output (without VCHIQ)                   | x              |
|                       | Hardware random number generator                    | x              |
|                       | Watchdog device                                     | x              |
|                       | Official 7" Raspberry Pi touch screen (v1 only)     | 5" and 7" v1/2 |
|                       | VCHIQ interface and audio service drivers           |                |
|                       | BCM54213PE Gigabit Ethernet NIC of Raspberry Pi 4   |                |
|                       | MACB / GEM Gigabit Ethernet NIC of Raspberry Pi 5   | x              |
|                       | Wireless LAN access                                 | x              |
|                       | Driver for XPT2046-based touch screens              | x              |
|                       | NVMe SSD driver for Raspberry Pi 5 (experimental)   | x              |
|                       |                                                     |                |
| USB                   | Host controller interface (HCI) drivers             | x              |
|                       | Standard hub driver (USB 2.0 only)                  | x              |
|                       | HID class device drivers (keyboard, mouse, gamepad) | x              |
|                       | Driver for on-board Ethernet device (SMSC951x)      |                |
|                       | Driver for on-board Ethernet device (LAN7800)       |                |
|                       | Driver for CDC Ethernet devices (RTL815x, QEMU)     |                |
|                       | Driver for USB mass storage devices (bulk only)     | x              |
|                       | Driver for USB floppy disk devices (experimental)   | x              |
|                       | Driver for USB audio streaming devices (RPi 4 only) | x              |
|                       | Drivers for different USB serial devices            | x              |
|                       | Audio class MIDI input support                      | x              |
|                       | Touchscreen driver (digitizer mode)                 | x              |
|                       | Printer driver                                      | x              |
|                       | MIDI gadget driver                                  |                |
|                       | Serial CDC gadget driver                            |                |
|                       | Mass-storage device gadget driver                   |                |
|                       | UAC1 audio gadget playback and recording driver     |                |
|                       |                                                     |                |
| File systems          | Internal FAT driver (limited function)              | x              |
|                       | FatFs driver (full function, by ChaN)               | x              |
|                       |                                                     |                |
| TCP/IP networking     | Protocols: ARP, IP, ICMP, IGMP, UDP, TCP            | x              |
|                       | Clients: DHCP, DNS, NTP, HTTP, Syslog, MQTT, mDNS   | x              |
|                       | Servers: HTTP, TFTP                                 | x              |
|                       | BSD-like C++ socket API                             | x              |
|                       |                                                     |                |
| Graphics              | OpenGL ES 1.1 and 2.0, OpenVG 1.1, EGL 1.4          |                |
|                       | (not on Raspberry Pi 4)                             |                |
|                       | uGUI (by Achim Doebler)                             |                |
|                       | LVGL (by LVGL Kft)                                  | x              |
|                       | 2D graphics class in base library                   | x              |
|                       |                                                     |                |
| Not supported         | Bluetooth                                           |                |

Support Status
--------------

This table lists the support status for the different Raspberry Pi models. Not listed models are not supported.

| Model                   | Status           | Remarks                          |
|-------------------------|------------------|----------------------------------|
| Raspberry Pi Model A    | Should work      |                                  |
| Raspberry Pi Model B R1 | Should work      |                                  |
| Raspberry Pi Model B R2 | Tested           |                                  |
| Raspberry Pi Model A+   | Tested           |                                  |
| Raspberry Pi Model B+   | Tested           |                                  |
|                         |                  |                                  |
| Raspberry Pi Zero       | Tested           |                                  |
| Raspberry Pi Zero W     | Tested           |                                  |
| Raspberry Pi Zero 2 W   | Tested           | WLAN unknown for new revision    |
|                         |                  |                                  |
| Raspberry Pi 2 Model B  | Tested           |                                  |
| Raspberry Pi 3 Model B  | Tested           |                                  |
| Raspberry Pi 3 Model A+ | Tested           |                                  |
| Raspberry Pi 3 Model B+ | Tested           |                                  |
| Raspberry Pi 4 Model B  | Tested           |                                  |
| Raspberry Pi 400        | Tested           |                                  |
| Raspberry Pi 5          | Tested           | With BCM2712 C1 and D0 steppings |
| Raspberry Pi 500        | Unknown          |                                  |
|                         |                  |                                  |
| Compute Module          | Reported to work | Unknown which devices work       |
| Compute Module 3        | Should work      |                                  |
| Compute Module 3+       | Reported to work | WLAN unknown                     |
| Compute Module 4        | Tested           | WLAN unknown                     |
| Compute Module 4S       | Unknown          |                                  |
| Compute Module 5        | Reported to work | Unknown which devices work       |
| Compute Module Zero     | Reported to work |                                  |

Build
-----

> For building 64-bit applications (AArch64) see the next section.

> Circle does not support 32-bit applications on the Raspberry Pi 5.

This describes building on PC Linux. See the file [doc/windows-build.txt](doc/windows-build.txt) for information about building on Windows. If building for the Raspberry Pi 1 you need a [toolchain](http://elinux.org/Rpi_Software#ARM) for the ARM1176JZF core (with EABI support). For Raspberry Pi 2/3/4 you need a toolchain with Cortex-A7/-A53/-A72 support. A toolchain, which works for all of these, can be downloaded [here](https://gitlab.arm.com/tooling/gnu-toolchains-for-arm). Circle has been tested with the version *15.2.Rel1* (arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-eabi.tar.xz) from this website. This is the recommended toolchain for AArch32 builds.

First edit the file *Rules.mk* and set the Raspberry Pi version (*RASPPI*, 1, 2, 3 or 4) and the *PREFIX* of your toolchain commands. Alternatively you can create a *Config.mk* file (which is ignored by git) and set the Raspberry Pi version and the *PREFIX* variable to the prefix of your compiler like this (don't forget the dash at the end):

```
RASPPI = 1
PREFIX = arm-none-eabi-
```

The following table gives support for selecting the right *RASPPI* value:

| RASPPI | Target         | Models                   | Optimized for |
| ------ | -------------- | ------------------------ | ------------- |
|      1 | kernel.img     | A, B, A+, B+, Zero, (CM) | ARM1176JZF-S  |
|      2 | kernel7.img    | 2, 3, Zero 2, (CM3)      | Cortex-A7     |
|      3 | kernel8-32.img | 3, Zero 2, (CM3)         | Cortex-A53    |
|      4 | kernel7l.img   | 4B, 400, CM4             | Cortex-A72    |

For a binary distribution you should do one build with *RASPPI = 1*, one with *RASPPI = 2* and one build with *RASPPI = 4* and include the created files *kernel.img*, *kernel7.img* and *kernel7l.img*. Optionally you can do a build with *RASPPI = 3* and add the created file *kernel8-32.img* to provide an optimized version for the Raspberry Pi 3.

The configuration file *Config.mk* can be created using the `configure` tool too. Please enter `./configure -h` for help on using it!

> There are a number of configurable system options in the file [include/circle/sysconfig.h](include/circle/sysconfig.h). Please have a look into this file to learn, how you can configure Circle for your purposes. Some hardware configurations may require modifications to these options (e.g. using USB on the CM4).

Then go to the build root of Circle and do:

```
./makeall clean
./makeall
```

By default only the Circle libraries are built. To build a sample program after `makeall` go to its subdirectory and do `make`.

You can also build Circle on the Raspberry Pi itself (set `PREFIX =` (empty)) on Raspbian but you need some method to put the *kernel.img* file onto the SD(HC) card. With an external USB card reader on model B+ or Raspberry Pi 2/3/4 model B (4 USB ports) this should be no problem.

AArch64
-------

Circle supports building 64-bit applications, which can be run on the Raspberry Pi 3, 4 or 5. There are also Raspberry Pi 2 versions and the Raspberry Pi Zero 2, which are based on the BCM2837 SoC. These Raspberry Pi versions can be used too (with `RASPPI = 3`).

The recommended toolchain to build 64-bit applications with Circle can be downloaded [here](https://gitlab.arm.com/tooling/gnu-toolchains-for-arm). Circle has been tested with the version *15.2.Rel1* (arm-gnu-toolchain-15.2.rel1-x86_64-aarch64-none-elf.tar.xz) from this website. This is the recommended toolchain for AArch64 builds.

There are distro-provided toolchains on certain Linux platforms (e.g. *g++-aarch64-linux-gnu* on Ubuntu or *gcc-c++-aarch64-linux-gnu* on Fedora), which may work with Circle and can be a quick way to use it, but you have to test this by yourself. If you encounter problems (e.g. no reaction at all, link failure with external library) using a distro-provided toolchain, please try the recommended toolchain (see above) first, before reporting an issue.

First edit the file *Rules.mk* and set the Raspberry Pi architecture (*AARCH*, 32 or 64) and the *PREFIX64* of your toolchain commands. The *RASPPI* variable has to be set to 3, 4 or 5 for `AARCH = 64`. Alternatively you can create a *Config.mk* file (which is ignored by git) and set the Raspberry Pi architecture and the *PREFIX64* variable to the prefix of your compiler like this (don't forget the dash at the end):

```
AARCH = 64
RASPPI = 3
PREFIX64 = aarch64-none-elf-
```

The configuration file *Config.mk* can be created using the `configure` tool too. Please enter `./configure -h` for help on using it!

Then go to the build root of Circle and do:

```
./makeall clean
./makeall
```

By default only the Circle libraries are built. To build a sample program after `makeall` go to its subdirectory and do `make`.

Installation
------------

Copy the Raspberry Pi firmware (from boot/ directory, do *make* there to get them) files along with the *kernel\*.img* (from sample/ subdirectory) to a SD(HC) card with FAT file system.

It is now always recommended to copy the file *config32.txt* (for 32-bit mode) or *config64.txt* (for 64-bit mode) from the boot/ directory to the SD(HC) card and to rename it to *config.txt* there. These files are especially required to enable FIQ use on the Raspberry Pi 4. Furthermore the additional file *armstub7-rpi4.bin* (for 32-bit mode) or *armstub8-rpi4.bin* (for 64-bit mode) is required on the SD card then. Please see [boot/README](boot/README) for information on how to build these files.

Finally put the SD(HC) card into the Raspberry Pi.

Directories
-----------

* include: The common header files, most class headers are in the include/circle/ subdirectory.
* lib: The Circle class implementation and support files (other libraries are in subdirectories of lib/).
* sample: Several sample applications using Circle in different subdirectories. The main function is implemented in the CKernel class.
* addon: Contains contributed libraries and samples (has to be build manually).
* app: Place your own applications here. If you have own libraries put them into app/lib/.
* boot: Do *make* in this directory to get the Raspberry Pi firmware files required to boot.
* doc: Additional documentation files.
* test: Several test programs, which test different features of Circle on the Raspberry Pi hardware.
* tools: Tools for building Circle and for using Circle more comfortable (e.g. a serial bootloader).
* unittest: Several unit test programs, which run on the development machine.

Classes
-------

The available Circle classes are listed in the file [doc/classes.txt](doc/classes.txt). If you have Doxygen installed on your computer you can build a [class documentation](doc/html/index.html) in doc/html/ using:

`./makedoc`

At the moment there are only a few classes described in detail for Doxygen.

Additional Topics
-----------------

* [Standard library support](doc/stdlib-support.txt)
* [Dynamic memory management and the "new" operator](doc/new-operator.txt)
* [DMA buffer requirements](doc/dma-buffer-requirements.txt)
* [Serial bootloader support](doc/bootloader.txt)
* [Multi-core support](doc/multicore.txt)
* [USB plug-and-play](doc/usb-plug-and-play.txt)
* [Debugging support](doc/debug.txt)
* [JTAG debugging](doc/debug-jtag.txt)
* [SWD debugging (Raspberry Pi 5)](doc/debug-swd.txt)
* [QEMU support](doc/qemu.txt)
* [Eclipse IDE support](doc/eclipse-support.txt)
* [About real-time applications](doc/realtime.txt)
* [cmdline.txt options](doc/cmdline.txt)
* [Screen escape sequences](doc/screen.txt)
* [Keyboard escape sequences](doc/keyboard.txt)
* [Clang support](doc/clang-support.txt)
* [Memory layout](doc/memorymap.txt)
* [Naming conventions](doc/naming-conventions.txt)
* [Address sanitizer](doc/kasan.txt)
* [Known issues](doc/issues.txt)

Trademarks
----------

Raspberry Pi is a trademark of Raspberry Pi Ltd.

Linux is a trademark of Linus Torvalds.

PS3 and PS4 are registered trademarks of Sony Computer Entertainment Inc.

Windows, Xbox 360 and Xbox One are trademarks of the Microsoft group of companies.

Nintendo Switch is a trademark of Nintendo.

Khronos and OpenVG are trademarks of The Khronos Group Inc.

OpenGL ES is a trademark of Silicon Graphics Inc.

The micro:bit brand belongs to the Micro:bit Educational Foundation.

HDMI is a registered trademark of HDMI Licensing Administrator, Inc.
