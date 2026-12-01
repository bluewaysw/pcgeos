# PC/GEOS
This repository is the official place to hold all the source codes around the PC/GEOS graphical user
interface and its sophisticated applications. It is the source to build SDK and release version of PC/GEOS.
It is the place to collaborate on further developments.

![Screenshot showing a typical GEOS desktop](TechDocs/Markdown/Art/title-screenshot.png)

The base of this repository is the source code used to build Breadbox Ensemble 4.13 reduced by some modules identified as critical in regard to the license chosen for the repository.

While now the WATCOM is used to compile the C parts, the full SDK is available for Windows and Linux.

# How to build?

## Prerequisites
The SDK requires "sed" (https://en.wikipedia.org/wiki/Sed) and "perl" (https://en.wikipedia.org/wiki/Perl) to be installed. Both are pre-installed in most Linux-distributions. Windows-users should install "sed" by adding the usr/bin of the official git distribution (https://git-scm.com) to the path (or Cygwin), and should use the perl-variant "Strawberry Perl" (http://strawberryperl.com/).

On Linux if you want to use swat for debugging with good system integration is is required to install xdotools package. It ensures swat receives the keyboard focus once needed.

## Install WATCOM and set environment
- Unzip WATCOM tools from a suitable [release-tar-gz](https://github.com/open-watcom/open-watcom-v2/releases/download/2020-12-01-Build/ow-snapshot.tar.gz) snapshot (currently tested: 2020-12-01) for instance to `C:\WATCOM-V2`
- add WATCOM env variable: `WATCOM=c:\WATCOM-V2`
- set `BASEBOX=basebox` to use the advanced emulator backend from [pcgeos-basebox](https://github.com/bluewaysw/pcgeos-basebox/tags) if it is on the executable path, alternatively you may provide the full path to the executable as well
- set `ROOT_DIR` to the root of the checkout
- set `LOCAL_ROOT` to a local working directory (can be empty at first, but should be under `pcgeos`, so you can use it for development of your own apps as well)
- add `C:\WATCOM-V2\binnt` to your system path variable
- add `bin` of the checkout of this repo to path variable
- add sed and perl to path variable - note the order to avoid loading the wrong Perl version. Example:

        set WATCOM=c:\WATCOM-V2
        set ROOT_DIR=C:\Geos\pcgeos
        set LOCAL_ROOT=c:\Geos\pcgeos\Local
        set BASEBOX=basebox
        PATH %WATCOM%\binnt;%ROOT_DIR%\bin;C:\Geos\pcgeos-basebox\binnt;%PATH%;c:\Program Files\Git\usr\bin

Document is work in progress.... stay tuned!


## Building PC/GEOS SDK
Build pmake tool:

    cd %ROOT_DIR%/Tools/pmake/pmake
    wmake install

Build all the other SDK Tools:

    cd %ROOT_DIR%/Installed/Tools
    pmake install

Build all PC/GEOS (target) components:

    cd %ROOT_DIR%/Installed
    pmake

Build the target environment:

    perl %ROOT_DIR%/Tools/build/product/bbxensem/Scripts/buildbbx.pl

  - the answers to the questions from the above perl-script are:
    - nt (for the platform)
    - y (for the EC version)
      - Alternatively, reply "n" for the NC ("release") version that is faster and corresponds to the actual release
      - The EC ("debug") version has stricter error checking and is better suited for debugging
    - n (as the build for Double-Byte Character Sets is not yet fully functional)
    - y (for the geodes)
    - n (for the VM files)
    - and then you'll have to enter the path to a "gbuild"-folder in your LOCAL_ROOT-folder.
  - BTW: It's expected that the current version of the perl-script creates several "Could not find file _name_ in any of the source trees."-messages.
  - Advanced use: You can use the EC target and the NC target simultaneously.
    - Build the EC target (answers nt/y/n/y/n/path). The path should end with `gbuild.ec`.
    - Build the NC target (answers nt/y/n/y/n/path). The path should end with `gbuild` or `gbuild.nc`.
    - The `target` command (see below) starts the EC target by default. To start the NC target, enter `target -n`.

Launch the target environment in dosbox:
- make sure dosbox is added to your path variable, or [pcgeos-basebox](https://github.com/bluewaysw/pcgeos-basebox/tags) is installed and configured using BASEBOX environmental variable
- `%ROOT_DIR%/bin/target` to launch the EC ("debug") version
  - the "swat" debugger stops immediately after the first stage of the boot process
  - enter `quit` at the "=>" prompt to detach the debugger and launch PC/GEOS stand-alone
    - or: enter `c` to launch with the debugger running in the background (slower)

Optional: launch the target in 86Box instead of dosbox. [86Box](https://86box.net) emulates real PC hardware (286 up to Pentium) and runs the target from a bootable FreeDOS disk image; swat is connected over the emulated serial port. To set it up once:
- install 86Box 6.0 or newer and its [ROM set](https://github.com/86Box/roms) (the `roms` folder next to the 86Box executable, or set `BOX86_ROMS` to it)
- Linux only: install `socat`
- set `USE_86BOX` to the full path of the 86Box executable, like `BASEBOX` for basebox. Example:

        set USE_86BOX=C:\86Box\86Box.exe

  or on Linux

        export USE_86BOX=$HOME/86Box/86Box.AppImage

- optionally select the emulated machine with `TARGET_PLATFORM` (`pm32` = Pentium, default; `pm16`, `rm16` = 286)
- build the SDK tools, the target components and the target environment as described above; with `USE_86BOX` set, `buildbbx` also creates the disk image (FreeDOS is downloaded and verified automatically on first use)
- `%ROOT_DIR%/bin/target` (or `target -n`) now starts 86Box and swat; swat waits until GEOS has booted on the emulated PC
- to switch back to dosbox/basebox, clear `USE_86BOX` (`set USE_86BOX=`)

The first start of a new machine needs one BIOS confirmation, and there are further settings; see [Run the target in 86Box](#run-the-target-in-86box).

## Customize target environment
If you want to customize the target environment settings only for yourself, you should not change the file `%ROOT_DIR%/bin/basebox.conf`.
- Create a file called basebox_user.conf in %LOCAL_ROOT% folder.
- Enter the new settings here. These settings overwrite those from basebox.conf. Example:
  - [cpu]
  - cycles=55000


## Run the target in 86Box
Instead of DOSBox/basebox, the target can run on an emulated PC in [86Box](https://86box.net) (version 6.0 or newer). The composed target is put on a bootable FreeDOS hard disk image, 86Box boots it, and swat connects over the emulated serial port (COM1) using the serial Swat stub. A short setup guide is in [Building PC/GEOS SDK](#building-pcgeos-sdk); this section is the reference.

Preconditions:
- 86Box 6.0+ with its [ROM set](https://github.com/86Box/roms). `target` checks that the ROMs of the selected machine are present. Set `BOX86_ROMS` to the ROM directory if it is not the `roms` folder next to the 86Box executable.
- Linux: `socat`. 86Box forwards the pseudo terminal of COM1 to a local TCP port with it; swat connects to that port.
- The SDK tools (including `img86box` and swat), the target components (including the serial Swat stub) and the target environment are built.
- FreeDOS: by default `bin/box86.pl` downloads FreeDOS 1.4 LiteUSB, the 8086 FreeDOS kernel and FreeCOM as listed in `bin/86box/freedos.manifest`, over HTTPS, and checks their SHA-256 before use. Alternatively set `FREEDOS_IMG` to a bootable FreeDOS hard disk image of your own. Drivers that the image only carries as packages (CuteMouse, HIMEMX, CD-ROM drivers) are unpacked automatically. Files in a directory given by `FREEDOS_SYSDIR` take precedence (e.g. a different kernel or driver).

Settings (environment variables):
- `USE_86BOX`: full path of the 86Box executable (a value like `1` uses 86Box from the path). If it is set, `buildbbx` and `target` use 86Box; if it is empty, dosbox/basebox is used.
- `TARGET_PLATFORM`: the emulated machine, default `pm32`:
  - `pm32`: Pentium 100, 32 MB, S3 Trio64 PCI, PS/2 mouse, serial link at 115200 baud
  - `pm16`: 286 at 12.5 MHz, 8 MB, Cirrus Logic GD5428 ISA, serial mouse on COM2, serial link at 57600 baud
  - `rm16`: as `pm16` with 2 MB
  - The 286 machines need a FreeDOS image whose MBR and boot code run on a 286 (FAT16 partition, MBR from FreeDOS FDISK, as in FreeDOS 1.4 LiteUSB); the downloaded kernel is the 8086 build. HIMEMX is not loaded there, as it needs a 386.
- `BOX86_ROMS`: 86Box ROM directory.
- `BOX86_PORT`: TCP port of the serial link on Linux (default 8079).
- `BOX86_NOSWAT=1`: `target` starts 86Box only, without swat (e.g. to check the machine). swat can then be attached by hand with `swat -serialpipe \\.\pipe\geosswat-<platform>-<ec|nec>` (Windows) or `swat` with `SWAT_SERIAL_TCP=127.0.0.1:8079` (Linux).
- `SWAT_ATTACH_WAIT`: how long swat waits for GEOS to come up on the emulated PC, in seconds (default 180).
- `BOX86_KEEP_CFG=1`: keep the existing 86Box configuration instead of regenerating it (e.g. while trying settings in the 86Box GUI).
- `GEOS_IMG_SIZE`: size of a new disk image in MB (default 256, at most 504).
- `GEOS_CDROM_DRIVE`: an ISO image, attached as CD-ROM (drive `R:` in DOS). `GEOS_CENTRAL_STORAGE` is only supported with basebox.

How it works:
- `buildbbx` (with `USE_86BOX` set) and `target` create or update the disk image with `img86box`. Updates are done in place: new and changed files of the target are copied, files removed from the target are deleted in `ENSEMBLE/SYSTEM`, `ENSEMBLE/WORLD` and `ENSEMBLE/FREEGEOS` only, so data written inside the emulator is kept. `perl %ROOT_DIR%/bin/box86.pl image --fresh` (add `-n` for the NC target) recreates the image.
- The image boots FreeDOS, loads CuteMouse (the target's mouse driver uses it) and starts the target with `ENSEMBLE\SETUP.BAT` and `SS.BAT` under the serial Swat stub.
- `target` writes the 86Box configuration, starts 86Box and then swat. Windows: COM1 is a named pipe, swat connects with `-serialpipe`. Linux: COM1 is forwarded to TCP by socat, which 86Box starts itself.
- The messages of `target` are kept in `box86.log` in the machine directory (swat clears the console).

First start of a new machine:
- `pm32`: the BIOS reports a CMOS checksum error once; press F1. 86Box keeps the settings.
- `pm16`, `rm16`: the Award 286 BIOS cannot detect hard disks. Enter setup with Ctrl-Alt-Esc, set Disk 1 to type 49 with the cylinders printed by `target` ("image geometry"), 16 heads and 63 sectors, then save with F10 and F5.

Files:
- `bin/86box/`: machine configuration layers (`base.cfg`, `platform/<platform>.cfg`, serial setup for Windows/Linux, CD-ROM) and `freedos.manifest`.
- `%LOCAL_ROOT%/86box_user.cfg` and `%LOCAL_ROOT%/86box_user.<platform>.cfg`: optional personal overrides, in 86Box's configuration file format. The `[img86box]` section of these files changes the disk image settings (see `bin/86box/base.cfg`).
- `%LOCAL_ROOT%/86box/<platform>.<ec|nec>/`: one machine per platform and build type: `86box.cfg` (generated on every start), `nvr/` (BIOS settings), `geos.img` (disk image), `box86.log` (and `86box.log` if 86Box writes one). Deleting the directory resets the machine.
- `%LOCAL_ROOT%/86box/freedos/`: downloaded FreeDOS files (cache; a `freedos.manifest` there overrides entries of the one in `bin/86box`).

After updating the sources, rebuild the SDK tools (`pmake install` in `Installed/Tools`), so that `img86box` and swat match `bin/box86.pl`.

# How to develop?

PC/GEOS comes with extensive technical documentation that describes tools, programming languages and API calls from the perspective of an SDK user. This documentation can be found in the `TechDocs` folder and is available in Markdown format.

You can find a browsable, searchable version of the documentation here: https://bluewaysw.github.io/pcgeos/

##
We are on https://discord.com/ for more efficient collaboration. Please register at https://discord.gg/qtMqgZXhf9 for blueway.Softworks or use an existing discord-account to get access to our developer community. Welcome!
