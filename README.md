# Deepin System Monitor

Deepin system monitor: a more user-friendly system monitor.

Thanks a lot for [Lily Rivers](https://github.com/VioletDarkKitty/system-monitor)'s working, this project used a lot of her code.

## macOS port

This fork runs deepin-system-monitor on macOS. It is macOS only: the Linux
build, the dock plugins and the privileged daemons are not built.

> **Tested only on a MacBook Pro with an Apple M3 Pro** (macOS 27, Homebrew
> Qt 6.12). Other Apple Silicon chips, older macOS versions and Intel Macs have
> not been tested.

### Dependencies

* brew install qt cmake ninja pkgconf spdlog uchardet icu4c dbus

### Build

* scripts/build-dtk-macos.sh            # vendored DTK, installed into .deps/dtk
* cmake -S . -B build/rel -G Ninja -DCMAKE_BUILD_TYPE=Release
* cmake --build build/rel

### Usage

* ./build/rel/deepin-system-monitor-main/deepin-system-monitor

### App bundle

* scripts/package-macos-app.sh          # build/package/Deepin System Monitor.app and a zip

The bundle carries Qt and DTK and is signed ad hoc, not notarized: on first
launch macOS asks for confirmation (right-click the app, then Open). The
"Build macOS app" GitHub Actions workflow builds the same zip on every push.

## Config file

* ~/Library/Preferences/deepin/deepin-system-monitor/config.conf

## Getting help

Any usage issues can ask for help via

* [Gitter](https://gitter.im/orgs/linuxdeepin/rooms)
* [IRC channel](https://webchat.freenode.net/?channels=deepin)
* [Forum](https://bbs.deepin.org)
* [WiKi](http://wiki.deepin.org/)

## Getting involved

We encourage you to report issues and contribute changes

* [Contribution guide for users](http://wiki.deepin.org/index.php?title=Contribution_Guidelines_for_Users)
* [Contribution guide for developers](http://wiki.deepin.org/index.php?title=Contribution_Guidelines_for_Developers).

## License

This project is licensed under GPLv3 or any later version.
