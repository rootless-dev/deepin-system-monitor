cmake_minimum_required(VERSION 3.10 FATAL_ERROR)

if (NOT DEFINED VERSION)
    set(VERSION 5.9.1000)
endif()

project(deepin_system_monitor_proj)

option(DOTEST "option for test" OFF)

# 是否开启单元测试编译
#set(DOTEST ON)

include(GNUInstallDirs)
if (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
   set(CMAKE_INSTALL_PREFIX /usr)
endif ()

#compile flags
if (CMAKE_BUILD_TYPE MATCHES Debug)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -g -Wall -Wextra")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g -Wall -Wextra")
  # Enable Qt builtin debug mode
  add_definitions("-DQT_MESSAGELOGCONTEXT")
  add_definitions("-DQT_NO_WARNING_OUTPUT")
else()
  # -Wl, -O2 Enable linker optimizations
  # -Wl, --gc-sections Remove unused code resulting from -fdsta-sections and
  # -ffunction-sections
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -O2")
  # macOS equivalent of --gc-sections
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-dead_strip")
endif()

# Hardening. Apple's ld has no -z relro/now/noexecstack: those are the defaults
# on macOS, and every executable is PIE.
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fstack-protector-all")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fstack-protector-all")

# The vendored DTK is installed here by scripts/build-dtk-macos.sh.
list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/.deps/dtk")

#判断龙芯架构
if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "mips64")
    SET(IS_LOONGARCH_TYPE 1)
elseif(${CMAKE_HOST_SYSTEM_PROCESSOR} MATCHES "__longarch64")
    SET(NOT_LOONGARCH_TYPE )
else()
    SET(IS_LOONGARCH_TYPE 0)
endif()

# Auto-detect Qt version (tries Qt6 first, falls back to Qt5)
# 注：不用 find_package(QT NAMES Qt6 Qt5 ...) 多名字探测——CMake 3.31 在
# 系统同时存在 Qt5/Qt6 config 且 cmake/Qt6 目录 mtime 异常（deb 打包归一化为
# 1970-01-01）时，<name>* 目录通配会漏掉 Qt6* 而静默回退 Qt5，导致 DTK_NS
# 变成 Qt5 版 Dtk 并因缺 libdtkcore-dev 配置失败。改为显式两步探测，语义
# 等价（优先 Qt6）且不受该问题影响。
find_package(Qt6 QUIET COMPONENTS Core)
if(Qt6_FOUND)
    set(QT_VERSION_MAJOR 6)
else()
    find_package(Qt5 REQUIRED COMPONENTS Core)
    set(QT_VERSION_MAJOR 5)
endif()
message(STATUS "Found Qt version: ${QT_VERSION_MAJOR}")

# Map to DTK version (Qt6→DTK6, Qt5→DTK5)
if (QT_VERSION_MAJOR MATCHES 6)
    set(DTK_VERSION_MAJOR 6)
else()
    set(DTK_VERSION_MAJOR)
endif()
message(STATUS "Build with DTK: ${DTK_VERSION_MAJOR}")
set(QT_NS Qt${QT_VERSION_MAJOR})
set(DTK_NS Dtk${DTK_VERSION_MAJOR})

# Deepin's chameleon QStyle, linked statically into the app
ADD_SUBDIRECTORY(3rdparty/dtk/chameleon)

#系统监视器主应用
ADD_SUBDIRECTORY(deepin-system-monitor-main)
# The dock plugins, the popup, the daemons and the privileged D-Bus services
# are parts of the Deepin desktop and are not built by the macOS port.

#单元测试
if(DOTEST)
    ADD_SUBDIRECTORY(tests)
endif()

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config.h.in ${CMAKE_CURRENT_SOURCE_DIR}/config.h)

#安装日志收集工具配置
set(journel_system_monitor_main assets/logconfig/org.deepin.system-monitor.json)
install(FILES ${journel_system_monitor_main} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/deepin-log-viewer/deepin-log.conf.d/)

#安装DConfig配置
set(APPID org.deepin.system-monitor)
set(system_monitor_main assets/configs/org.deepin.system-monitor.json)
set(system_monitor_daemon assets/configs/org.deepin.system-monitor.daemon.json)
set(system_monitor_plugin assets/configs/org.deepin.system-monitor.plugin.json)
set(system_monitor_plugin_popup assets/configs/org.deepin.system-monitor.plugin.popup.json)
set(system_monitor_plugin_server assets/configs/org.deepin.system-monitor.server.json)

# DTK6 提供 dtk_add_config_meta_files 命令，DTK5 需要手动安装
# 需要显式引入 DConfig 模块以确保 DSG_DATA_DIR 在当前作用域可用
if (DTK_VERSION_MAJOR EQUAL 6)
    find_package(Dtk${DTK_VERSION_MAJOR}DConfig QUIET)
endif()

if (COMMAND dtk_add_config_meta_files)
    dtk_add_config_meta_files(APPID ${APPID} FILES ${system_monitor_main})
    dtk_add_config_meta_files(APPID ${APPID} FILES ${system_monitor_daemon})
    dtk_add_config_meta_files(APPID ${APPID} FILES ${system_monitor_plugin})
    dtk_add_config_meta_files(APPID ${APPID} FILES ${system_monitor_plugin_popup})
    dtk_add_config_meta_files(APPID ${APPID} FILES ${system_monitor_plugin_server})
    message("-- DConfig is supported by DTK (using dtk_add_config_meta_files)")
else()
    install(FILES ${system_monitor_main} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/dsg/configs/${APPID}/)
    install(FILES ${system_monitor_daemon} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/dsg/configs/${APPID}/)
    install(FILES ${system_monitor_plugin} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/dsg/configs/${APPID}/)
    install(FILES ${system_monitor_plugin_popup} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/dsg/configs/${APPID}/)
    install(FILES ${system_monitor_plugin_server} DESTINATION ${CMAKE_INSTALL_PREFIX}/share/dsg/configs/${APPID}/)
    message("-- DConfig fallback: installing config files directly")
endif()

# Stage the DConfig meta files in the build tree, where main.cpp points
# DSG_DATA_DIRS when it is unset, so a build runs with the shipped defaults
# (the log rules among them) without being installed.
set(DSG_BUILD_DIR ${CMAKE_BINARY_DIR}/share/dsg/configs/${APPID})
configure_file(${system_monitor_main} ${DSG_BUILD_DIR}/org.deepin.system-monitor.json COPYONLY)
