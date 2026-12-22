// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QColor>
#include <QMap>
#include <QVariantMap>
#include <qdbusextratypes.h>
#include <qobjectdefs.h>
#include <QEvent>

class QDBusMessage;
class QDBusInterface;
class QPalette;
class QGSettings;

class SettingsPortal : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Settings")
    Q_PROPERTY(uint version READ version CONSTANT)
    inline uint version() const { return 1; }

public:
    // Values of org.freedesktop.appearance color-scheme
    enum ColorScheme : uint {
        NoPreference = 0,
        PreferDark = 1,
        PreferLight = 2,
    };

    explicit SettingsPortal(QObject *parent);
    ~SettingsPortal() = default;
    bool eventFilter(QObject *obj, QEvent *event) override;

    // Values reported by the compositor, used instead of the Qt palette once set.
    void setColorScheme(uint scheme);
    void setAccentColor(const QColor &color);

public slots:
    QMap<QString, QVariantMap> ReadAll(const QStringList &groups);
    QDBusVariant Read(const QString &group, const QString &key, const QDBusMessage &message);

signals:
    void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
private slots:
    void initAppearanceService();
    void dropAppearanceService();
    void onAppearanceChanged(const QString &property, const QString &value);
    void refreshFromAppearanceService();
private:
    void onPaletteChanged(const QPalette &palette);
    QVariant appearanceProperty(const QString &name);
    void updateAccentFromActiveColors(uint scheme);
    QColor paletteAccentColor() const;
    QColor currentAccentColor() const;
    QDBusVariant readFdoColorScheme() const;
    QDBusVariant readAccentColor() const ;

    QGSettings *m_interfaceSettings = nullptr;
    QGSettings *m_wmSettings = nullptr;
    bool m_hasColorScheme = false;
    uint m_colorScheme = NoPreference;
    bool m_hasAccentColor = false;
    QColor m_accentColor;
    QStringList m_activeColors;
    QDBusInterface *m_appearance = nullptr;
    QDBusInterface *m_appearanceProperties = nullptr;
};
