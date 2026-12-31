find_package(
    Qt6 CONFIG REQUIRED COMPONENTS
    Core
    Concurrent
    DBus
    Widgets
    WaylandClient
    LinguistTools)
find_package(Qt6WaylandScannerTools REQUIRED)
find_package(Dtk6 REQUIRED COMPONENTS Core Widget)
find_package(TreelandProtocols REQUIRED)

set_source_files_properties(
                      ${CMAKE_SOURCE_DIR}/misc/org.freedesktop.Notifications.xml
                      PROPERTIES
                      CLASSNAME
                        NotificationService
                      NO_NAMESPACE
                        OFF
)

qt6_add_dbus_interface(NotificationInterface
                      ${CMAKE_SOURCE_DIR}/misc/org.freedesktop.Notifications.xml
                      notification_interface
)

set(SRC
    ${NotificationInterface}
    xdg-desktop-portal-dde.cpp
    ddesktopportal.h
    ddesktopportal.cpp
    screenshot.h
    screenshot.cpp
    background.h
    background.cpp
    filechooser.h
    filechooser.cpp
    wallpaper.h
    wallpaper.cpp
    notification.h
    notification.cpp
    settings.h
    settings.cpp
    inhibit.h
    inhibit.cpp
    appchooser.h
    appchooser.cpp
    appchooserdialog.h
    appchooserdialog.cpp
    appchooserdelegate.h
    appchooserdelegate.cpp
    appchoosermodel.h
    appchoosermodel.cpp
    iteminfo.h
    iteminfo.cpp
    account.h
    account.cpp
    access.cpp
    access.h
    accessdialogtypes.h
    accessdialogtypes.cpp
    globalshortcut.h
    globalshortcut.cpp
    globalshortcuttypes.h
    globalshortcuttypes.cpp
    globalshortcutrequest.h
    globalshortcutrequest.cpp
    globalshortcutsession.h
    globalshortcutsession.cpp
    globalshortcutscontroller.h
    globalshortcutscontroller.cpp
    globalshortcutsmanagement.h
    globalshortcutsmanagement.cpp
    lockdown.h
    lockdown.cpp
    secret.h
    secret.cpp
    request.h
    request.cpp
    dbushelpers.h
    utils.h
    utils.cpp
    accessdialog.h
    accessdialog.cpp
)

qt_add_executable(${PROJECT_NAME}
    ${SRC})

target_link_libraries(${PROJECT_NAME} PUBLIC
    Dtk6::Widget
    Qt::Core
    Qt::Widgets
    Qt::Gui
    Qt::DBus
    Qt::Concurrent
    Qt::WaylandClient
    xdg-desktop-portal-dde-wayland
    PkgConfig::GSETTINGS_QT
    )

install(TARGETS ${PROJECT_NAME} DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})

# Translation configuration
file(GLOB TS_FILES "${CMAKE_SOURCE_DIR}/misc/translations/translations/*.ts")
qt_add_translations(${PROJECT_NAME}
    TS_FILES ${TS_FILES}
    QM_FILES_OUTPUT_VARIABLE QM_FILES
    LUPDATE_OPTIONS -no-ui-lines -locations none
)
install(FILES ${QM_FILES} DESTINATION share/${PROJECT_NAME}/translations)

add_subdirectory(wayland)
