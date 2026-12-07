# The chameleon QStyle from linuxdeepin/qt6integration (styleplugins/chameleon),
# which gives DTK applications the Deepin look. DApplication asks for it with
# setStyle("chameleon"); without it Qt silently falls back to the macOS style.
#
# Built as a static plugin and linked into the app (Q_IMPORT_PLUGIN), so it is
# found without installing anything into a Qt plugin path.

find_package(${QT_NS} REQUIRED COMPONENTS Core Gui Widgets)
find_package(${QT_NS} REQUIRED COMPONENTS CorePrivate GuiPrivate WidgetsPrivate)
find_package(${DTK_NS} REQUIRED COMPONENTS Widget)

qt_add_plugin(chameleonstyle STATIC
    CLASS_NAME ChameleonStylePlugin
    PLUGIN_TYPE styles
)

target_sources(chameleonstyle PRIVATE
    main.cpp
    chameleonstyle.cpp
    chameleonstyle.h
    common.h
    dstyleanimation.cpp
    dstyleanimation.h
)

set_target_properties(chameleonstyle PROPERTIES AUTOMOC ON CXX_STANDARD 17)

target_link_libraries(chameleonstyle PRIVATE
    ${DTK_NS}::Widget
    ${QT_NS}::CorePrivate
    ${QT_NS}::GuiPrivate
    ${QT_NS}::WidgetsPrivate
)
