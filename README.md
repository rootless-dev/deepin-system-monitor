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

## Download

The "Build macOS app" GitHub Actions workflow builds the app on every pull
request and push to `master`; the zipped `.app` is attached to each run as an
artifact. That build runs on GitHub's latest macOS image and needs the same
macOS version or later, on Apple Silicon.

The app is signed ad hoc and not notarized, so macOS asks for confirmation on
first launch: right-click the app, then choose Open.

## Building

### Dependencies

* Xcode command line tools
* brew install qt cmake ninja pkgconf spdlog uchardet icu4c dbus

### Build and run

* scripts/build-dtk-macos.sh            # vendored DTK (3rdparty/dtk), installed into .deps/dtk
* cmake -S . -B build/rel -G Ninja -DCMAKE_BUILD_TYPE=Release
* cmake --build build/rel
* ./build/rel/deepin-system-monitor-main/deepin-system-monitor

### App bundle

* scripts/package-macos-app.sh          # build/package/Deepin System Monitor.app and a zip

The bundle carries Qt, DTK and every other non-system library, and only runs
on the macOS version it was built on or later.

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
