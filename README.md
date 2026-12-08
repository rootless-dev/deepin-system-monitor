# Deepin System Monitor for macOS

A port of [Deepin System Monitor](https://github.com/linuxdeepin/deepin-system-monitor)
to macOS: processes, services, users, and live CPU, memory, GPU, network and
disk monitoring, with the Deepin look.

> **macOS only.** This fork no longer builds or runs on Linux: the Linux data
> sources (procfs, sysfs, netlink, udev, X11, systemd) were replaced by their
> macOS equivalents, and the Linux CI was removed. For Linux, use the
> [upstream project](https://github.com/linuxdeepin/deepin-system-monitor).

> **Tested only on a MacBook Pro with an Apple M3 Pro** (macOS 27, Homebrew
> Qt 6.12). Other Apple Silicon chips, older macOS versions and Intel Macs have
> not been tested.

## Features

* Processes tab: CPU, GPU, memory, network traffic and disk I/O per process,
  including other users' processes
* Services tab on launchd
* Users tab from the local directory
* Monitor column and detail pages for CPU (overall or per core, grouped into
  performance and efficiency cores), memory, GPU, network and disk
* Light and dark appearance following macOS, frosted menus and a glass sidebar

## Where the data comes from

* CPU, memory, disks, network: sysctl, Mach host statistics, IOKit,
  getifaddrs/IFMIB, CoreWLAN
* Processes: libproc; other users' processes through the system's `/bin/ps`
* Per-process network traffic: the system's `nettop`
* GPU: IOAccelerator performance statistics; per-process GPU time from the
  GPU's user clients
* Services: launchd

No helper or daemon runs as root.

## Building and installing

There is no prebuilt download: build the app on your own Mac.

### Requirements

* A Mac with Apple Silicon (the only kind tested)
* Xcode command line tools: `xcode-select --install`
* [Homebrew](https://brew.sh)
* About 3 GB of free disk space, Homebrew's Qt included

### Build the app

```sh
git clone https://github.com/rootless-dev/deepin-system-monitor.git
cd deepin-system-monitor
scripts/build-macos-app.sh --install
```

The script:

1. installs the missing Homebrew dependencies (qt, cmake, ninja, pkgconf,
   spdlog, uchardet, icu4c, dbus)
2. builds the vendored DTK into `.deps/dtk`; this takes several minutes the
   first time and is skipped later unless Homebrew updated Qt or another
   library DTK links
3. builds the app into `build/rel`
4. packages `build/package/Deepin System Monitor.app` and a zip of it
5. with `--install`, copies the app into `/Applications`

Without `--install`, open `build/package/Deepin System Monitor.app` from
Finder or copy it wherever you like. The app carries Qt, DTK and every other
library it needs, so it keeps working if Homebrew changes later, but only on
the macOS version it was built on or newer.

To update, pull the latest changes and run the script again.

### Developer build

To work on the code without packaging, after the script has run once:

* cmake --build build/rel
* ./build/rel/deepin-system-monitor-main/deepin-system-monitor

Or step by step:

* scripts/build-dtk-macos.sh            # vendored DTK (3rdparty/dtk), installed into .deps/dtk
* cmake -S . -B build/rel -G Ninja -DCMAKE_BUILD_TYPE=Release
* cmake --build build/rel
* scripts/package-macos-app.sh          # the .app bundle and its zip

## Not available on macOS

* The dock plugins, the popup and the privileged daemons of the Deepin desktop
* Translations: the interface is in English

## Config file

* ~/Library/Preferences/deepin/deepin-system-monitor/config.conf

## Getting help and getting involved

Report problems with the macOS port, and send changes, through this
repository's issues and pull requests. Problems that also happen on Linux
belong [upstream](https://github.com/linuxdeepin/deepin-system-monitor).

## Credits

Deepin System Monitor is developed by UnionTech Software Technology and the
Deepin community. Thanks a lot for
[Lily Rivers](https://github.com/VioletDarkKitty/system-monitor)'s working,
this project used a lot of her code.

## License

This project is licensed under GPLv3 or any later version.
