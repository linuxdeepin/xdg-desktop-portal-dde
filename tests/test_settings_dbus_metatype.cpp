// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "dbushelpers.h"
#include "settings.h"

#include <QApplication>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QGSettings/QGSettings>
#include <QMetaMethod>
#include <QPalette>

#include <cstring>
#include <iostream>

namespace {

bool expectMethodReturnSignature(const QMetaObject &metaObject,
                                 const char *methodName,
                                 const char *expectedSignature)
{
    for (int index = metaObject.methodOffset(); index < metaObject.methodCount(); ++index) {
        const QMetaMethod method = metaObject.method(index);
        if (method.methodType() != QMetaMethod::Slot || method.name() != methodName) {
            continue;
        }

        const char *signature = QDBusMetaType::typeToSignature(method.returnMetaType());
        const char *actualSignature = signature && *signature ? signature : "<none>";
        if (std::strcmp(actualSignature, expectedSignature) != 0) {
            std::cerr << "Expected " << methodName << " D-Bus return signature "
                      << expectedSignature << ", got " << actualSignature << '\n';
            return false;
        }
        return true;
    }

    std::cerr << "Could not find Settings slot " << methodName << '\n';
    return false;
}

} // namespace

int main(int argc, char *argv[])
{
    qunsetenv("QT_SCALE_FACTOR_ROUNDING_POLICY");
    QApplication app(argc, argv);
    QObject parent;
    SettingsPortal portal(&parent);

    if (!expectMethodReturnSignature(SettingsPortal::staticMetaObject, "ReadAll", "a{sa{sv}}")
        || !expectMethodReturnSignature(SettingsPortal::staticMetaObject, "Read", "v")) {
        return 1;
    }

    VariantMapMap settings;
    const bool invoked = QMetaObject::invokeMethod(
            &portal,
            "ReadAll",
            Qt::DirectConnection,
            Q_RETURN_ARG(VariantMapMap, settings),
            Q_ARG(QStringList, QStringList{ QStringLiteral("org.freedesktop.appearance") }));
    if (!invoked) {
        std::cerr << "Could not invoke Settings.ReadAll with a VariantMapMap return value\n";
        return 1;
    }

    const QVariantMap appearance = settings.value(QStringLiteral("org.freedesktop.appearance"));
    if (!appearance.contains(QStringLiteral("color-scheme"))
        || !appearance.contains(QStringLiteral("accent-color"))) {
        std::cerr << "ReadAll did not return both appearance settings\n";
        return 1;
    }

    const QMetaType accentType = appearance.value(QStringLiteral("accent-color")).metaType();
    const char *accentSignature = QDBusMetaType::typeToSignature(accentType);
    const char *actualAccentSignature =
            accentSignature && *accentSignature ? accentSignature : "<unregistered>";
    if (std::strcmp(actualAccentSignature, "(ddd)") != 0) {
        std::cerr << "Expected accent-color D-Bus signature (ddd), got " << actualAccentSignature
                  << '\n';
        return 1;
    }

    QDBusVariant colorScheme;
    const bool readInvoked =
            QMetaObject::invokeMethod(&portal,
                                      "Read",
                                      Qt::DirectConnection,
                                      Q_RETURN_ARG(QDBusVariant, colorScheme),
                                      Q_ARG(QString, QStringLiteral("org.freedesktop.appearance")),
                                      Q_ARG(QString, QStringLiteral("color-scheme")),
                                      Q_ARG(QDBusMessage, QDBusMessage()));
    if (!readInvoked || colorScheme.variant().metaType() != QMetaType::fromType<uint>()) {
        std::cerr << "Settings.Read did not return an unsigned color-scheme variant\n";
        return 1;
    }

    if (QGSettings::isSchemaInstalled(QByteArrayLiteral("org.gnome.desktop.interface"))
        && QGSettings::isSchemaInstalled(QByteArrayLiteral("org.gnome.desktop.wm.preferences"))) {
        QGSettings interfaceSettings(QByteArrayLiteral("org.gnome.desktop.interface"));
        QGSettings wmSettings(QByteArrayLiteral("org.gnome.desktop.wm.preferences"));
        const QString expectedTheme = interfaceSettings.get(QStringLiteral("gtkTheme")).toString();
        const QString expectedButtonLayout = wmSettings.get(QStringLiteral("buttonLayout")).toString();

        VariantMapMap gnomeSettings;
        const QStringList gnomeGroups = { QStringLiteral("org.gnome.desktop.interface"),
                                          QStringLiteral("org.gnome.desktop.wm.preferences") };
        const bool gnomeInvoked = QMetaObject::invokeMethod(
                &portal,
                "ReadAll",
                Qt::DirectConnection,
                Q_RETURN_ARG(VariantMapMap, gnomeSettings),
                Q_ARG(QStringList, gnomeGroups));
        if (!gnomeInvoked
            || gnomeSettings.value(QStringLiteral("org.gnome.desktop.interface")).value(QStringLiteral("gtk-theme")).toString() != expectedTheme
            || gnomeSettings.value(QStringLiteral("org.gnome.desktop.wm.preferences")).value(QStringLiteral("button-layout")).toString() != expectedButtonLayout) {
            std::cerr << "ReadAll did not forward the GTK appearance values\n";
            return 1;
        }

        QDBusVariant gtkTheme;
        const bool gtkReadInvoked =
                QMetaObject::invokeMethod(&portal,
                                          "Read",
                                          Qt::DirectConnection,
                                          Q_RETURN_ARG(QDBusVariant, gtkTheme),
                                          Q_ARG(QString, QStringLiteral("org.gnome.desktop.interface")),
                                          Q_ARG(QString, QStringLiteral("gtk-theme")),
                                          Q_ARG(QDBusMessage, QDBusMessage()));
        if (!gtkReadInvoked || gtkTheme.variant().toString() != expectedTheme) {
            std::cerr << "Settings.Read did not return the GTK theme value\n";
            return 1;
        }
    }

    const QString group = QStringLiteral("org.freedesktop.appearance");
    const QString key = QStringLiteral("color-scheme");
    QPalette palette = app.palette();
    palette.setColor(QPalette::Window, Qt::black);
    app.setPalette(palette);
    portal.setColorScheme(SettingsPortal::PreferLight);
    if (portal.Read(group, key, QDBusMessage()).variant().toUInt() != SettingsPortal::PreferLight) {
        std::cerr << "An explicit scheme should take priority over the palette\n";
        return 1;
    }

    uint notified = SettingsPortal::NoPreference;
    QObject receiver;
    QObject::connect(&portal, &SettingsPortal::SettingChanged, &receiver,
                     [&](const QString &name, const QString &setting, const QDBusVariant &value) {
                         if (name == group && setting == key)
                             notified = value.variant().toUInt();
                     });
    if (!QMetaObject::invokeMethod(&portal, "onAppearanceChanged", Qt::DirectConnection,
                                   Q_ARG(QString, QStringLiteral("GlobalTheme")),
                                   Q_ARG(QString, QStringLiteral("nirvana")))
        || portal.Read(group, key, QDBusMessage()).variant().toUInt() != SettingsPortal::PreferDark
        || notified != SettingsPortal::PreferDark) {
        std::cerr << "An unqualified theme should restore the dark palette and notify clients\n";
        return 1;
    }

    palette.setColor(QPalette::Window, Qt::white);
    app.setPalette(palette);
    if (portal.ReadAll({ group }).value(group).value(key).toUInt() != SettingsPortal::PreferLight
        || notified != SettingsPortal::PreferLight) {
        std::cerr << "Palette changes should still reach clients after fallback\n";
        return 1;
    }

    return 0;
}
