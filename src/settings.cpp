// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settings.h"

#include "dbushelpers.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>
#include <QPalette>
#include <QEvent>
#include <QGSettings/QGSettings>
#include <QList>
#include <QPair>

Q_LOGGING_CATEGORY(XdgDesktopDDESetting, "xdg-dde-settings")

static constexpr auto AppearanceService = "org.deepin.dde.Appearance1";
static constexpr auto AppearancePath = "/org/deepin/dde/Appearance1";
static constexpr auto AppearanceInterface = "org.deepin.dde.Appearance1";
static constexpr auto InterfaceGroup = "org.gnome.desktop.interface";
static constexpr auto WmPreferencesGroup = "org.gnome.desktop.wm.preferences";

// Portals expose GSettings by their dash-separated D-Bus key names while
// QGSettings uses camelCase.  Only appearance-related keys are forwarded so
// sandboxed GTK applications see the same settings as native ones.
using PassthroughKey = QPair<QString, QString>;
static const QList<PassthroughKey> InterfaceKeys = {
    { QStringLiteral("gtk-theme"), QStringLiteral("gtkTheme") },
    { QStringLiteral("icon-theme"), QStringLiteral("iconTheme") },
    { QStringLiteral("font-name"), QStringLiteral("fontName") },
    { QStringLiteral("monospace-font-name"), QStringLiteral("monospaceFontName") },
    { QStringLiteral("cursor-theme"), QStringLiteral("cursorTheme") },
    { QStringLiteral("cursor-size"), QStringLiteral("cursorSize") },
    { QStringLiteral("color-scheme"), QStringLiteral("colorScheme") },
    { QStringLiteral("document-font-name"), QStringLiteral("documentFontName") },
    { QStringLiteral("text-scaling-factor"), QStringLiteral("textScalingFactor") },
    { QStringLiteral("enable-animations"), QStringLiteral("enableAnimations") },
};
static const QList<PassthroughKey> WmPreferencesKeys = {
    { QStringLiteral("button-layout"), QStringLiteral("buttonLayout") },
};

static uint colorSchemeFromTheme(const QString &theme)
{
    if (theme.endsWith(QLatin1String("dark")))
        return SettingsPortal::PreferDark;
    if (theme.endsWith(QLatin1String("light")))
        return SettingsPortal::PreferLight;
    return SettingsPortal::NoPreference;
}

static bool groupMatches(const QString &group, const QStringList &patterns)
{
    for (const QString &pattern : patterns) {
        if (pattern.isEmpty()) {
            return true;
        }

        if (pattern == group) {
            return true;
        }

        if (pattern.endsWith(QLatin1Char('*'))
            && group.startsWith(pattern.left(pattern.length() - 1))) {
            return true;
        }
    }

    return false;
}

/* accent-color */
struct AccentColorArray
{
    double r = 0.0; // 0-1
    double g = 0.0; // 0-1
    double b = 0.0; // 0-1

    operator QVariant() const { return QVariant::fromValue(*this); }
};
Q_DECLARE_METATYPE(AccentColorArray)

QDBusArgument &operator<<(QDBusArgument &argument, const AccentColorArray &item)
{
    argument.beginStructure();
    argument << item.r << item.g << item.b;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, AccentColorArray &item)
{
    argument.beginStructure();
    argument >> item.r >> item.g >> item.b;
    argument.endStructure();
    return argument;
}

SettingsPortal::SettingsPortal(QObject *parent)
    : QDBusAbstractAdaptor(parent)
{
    qDBusRegisterMetaType<VariantMapMap>();
    qDBusRegisterMetaType<AccentColorArray>();
    qApp->installEventFilter(this);

    if (QGSettings::isSchemaInstalled(QByteArrayLiteral("org.gnome.desktop.interface"))) {
        m_interfaceSettings = new QGSettings(QByteArrayLiteral("org.gnome.desktop.interface"), QByteArray(), this);
        connect(m_interfaceSettings, &QGSettings::changed, this, [this](const QString &key) {
            for (const auto &item : InterfaceKeys) {
                if (item.first == key || item.second == key) {
                    Q_EMIT SettingChanged(QString::fromLatin1(InterfaceGroup), item.first,
                                          QDBusVariant(m_interfaceSettings->get(item.second)));
                    break;
                }
            }
        });
    }
    if (QGSettings::isSchemaInstalled(QByteArrayLiteral("org.gnome.desktop.wm.preferences"))) {
        m_wmSettings = new QGSettings(QByteArrayLiteral("org.gnome.desktop.wm.preferences"), QByteArray(), this);
        connect(m_wmSettings, &QGSettings::changed, this, [this](const QString &key) {
            for (const auto &item : WmPreferencesKeys) {
                if (item.first == key || item.second == key) {
                    Q_EMIT SettingChanged(QString::fromLatin1(WmPreferencesGroup), item.first,
                                          QDBusVariant(m_wmSettings->get(item.second)));
                    break;
                }
            }
        });
    }

    // The Qt palette is only accurate if the DDE platform theme was loaded, which
    // is not guaranteed for a service started by the session bus. Ask the
    // appearance daemon directly on X11; Wayland uses the compositor protocol.
    if (QGuiApplication::platformName() != QLatin1String("wayland")) {
        auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(AppearanceService),
                                                QDBusConnection::sessionBus(),
                                                QDBusServiceWatcher::WatchForOwnerChange,
                                                this);
        connect(watcher, &QDBusServiceWatcher::serviceRegistered,
                this, &SettingsPortal::initAppearanceService);
        connect(watcher, &QDBusServiceWatcher::serviceUnregistered,
                this, &SettingsPortal::dropAppearanceService);
        initAppearanceService();
    }
}

void SettingsPortal::initAppearanceService()
{
    if (m_appearance)
        return;

    const QDBusConnection bus = QDBusConnection::sessionBus();
    auto *appearance = new QDBusInterface(QString::fromLatin1(AppearanceService),
                                          QString::fromLatin1(AppearancePath),
                                          QString::fromLatin1(AppearanceInterface),
                                          bus,
                                          this);
    if (!appearance->isValid()) {
        delete appearance;
        return;
    }
    appearance->setTimeout(1000);

    auto *properties = new QDBusInterface(QString::fromLatin1(AppearanceService),
                                          QString::fromLatin1(AppearancePath),
                                          QStringLiteral("org.freedesktop.DBus.Properties"),
                                          bus,
                                          this);
    properties->setTimeout(1000);

    m_appearance = appearance;
    m_appearanceProperties = properties;

    if (!connect(appearance, SIGNAL(Changed(QString, QString)), this,
                 SLOT(onAppearanceChanged(QString, QString)))) {
        qCWarning(XdgDesktopDDESetting) << "cannot subscribe to appearance changes";
    }

    refreshFromAppearanceService();
}

void SettingsPortal::dropAppearanceService()
{
    delete m_appearance;
    m_appearance = nullptr;
    delete m_appearanceProperties;
    m_appearanceProperties = nullptr;

    // Without the daemon only the palette is left; report what actually changed
    // instead of keeping the daemon's last values forever.
    const uint previousScheme = readFdoColorScheme().variant().toUInt();
    const QColor previousAccent = currentAccentColor();
    m_hasColorScheme = false;
    m_hasAccentColor = false;
    m_activeColors.clear();

    if (readFdoColorScheme().variant().toUInt() != previousScheme) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("color-scheme"),
                              readFdoColorScheme());
    }
    if (currentAccentColor() != previousAccent) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("accent-color"),
                              readAccentColor());
    }
}

QVariant SettingsPortal::appearanceProperty(const QString &name)
{
    const QDBusMessage reply = m_appearanceProperties->call(
            QStringLiteral("Get"), QString::fromLatin1(AppearanceInterface), name);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        qCDebug(XdgDesktopDDESetting) << "appearance property" << name << "failed:" << reply.type()
                                      << reply.errorName() << reply.errorMessage();
        return {};
    }

    return qvariant_cast<QDBusVariant>(reply.arguments().first()).variant();
}

void SettingsPortal::refreshFromAppearanceService()
{
    const QString theme = appearanceProperty(QStringLiteral("GlobalTheme")).toString();
    const QColor accent =
            QColor::fromString(appearanceProperty(QStringLiteral("QtActiveColor")).toString());
    m_activeColors = m_appearance->call(QStringLiteral("GetActiveColors"))
                             .arguments()
                             .value(0)
                             .toString()
                             .split(QLatin1Char(','));
    qCDebug(XdgDesktopDDESetting) << "appearance refresh: theme" << theme << "accent" << accent;

    if (!theme.isEmpty())
        setColorScheme(colorSchemeFromTheme(theme));

    if (accent.isValid())
        setAccentColor(accent);
}

void SettingsPortal::onAppearanceChanged(const QString &property, const QString &value)
{
    // The daemon emits both "GlobalTheme"/"QtActiveColor" (XSettings path) and
    // "globaltheme"/"activecolor" (DConfig path), the latter carrying the pair
    // of light and dark active colors.
    const QString key = property.toLower();
    if (key == QLatin1String("globaltheme")) {
        const uint scheme = colorSchemeFromTheme(value);
        setColorScheme(scheme);
        updateAccentFromActiveColors(scheme);
    } else if (key == QLatin1String("qtactivecolor")) {
        const QColor accent = QColor::fromString(value);
        if (accent.isValid())
            setAccentColor(accent);
    } else if (key == QLatin1String("activecolor")) {
        m_activeColors = value.split(QLatin1Char(','));
        updateAccentFromActiveColors(m_colorScheme);
    }
}

void SettingsPortal::updateAccentFromActiveColors(uint scheme)
{
    if (m_activeColors.size() != 2)
        return;

    const QString hex = m_activeColors.at(scheme == PreferDark ? 1 : 0);
    const QColor accent = QColor::fromString(hex);
    if (accent.isValid())
        setAccentColor(accent);
}

bool SettingsPortal::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::ApplicationPaletteChange) {
        onPaletteChanged(qApp->palette());
    }
    return QDBusAbstractAdaptor::eventFilter(obj, event);
}

QDBusVariant SettingsPortal::Read(const QString &group,
                                  const QString &key,
                                  const QDBusMessage &message)
{
    qCDebug(XdgDesktopDDESetting) << "Read: group " << group << " key " << key;

    auto readGSetting = [](QGSettings *settings,
                           const QList<PassthroughKey> &keys,
                           const QString &requestedKey) -> QVariant {
        if (!settings)
            return {};
        for (const auto &item : keys) {
            if (item.first == requestedKey)
                return settings->get(item.second);
        }
        return {};
    };
    if (group == QLatin1String(InterfaceGroup)) {
        for (const auto &item : InterfaceKeys) {
            if (item.first == key)
                return QDBusVariant(readGSetting(m_interfaceSettings, InterfaceKeys, key));
        }
    } else if (group == QLatin1String(WmPreferencesGroup)) {
        for (const auto &item : WmPreferencesKeys) {
            if (item.first == key)
                return QDBusVariant(readGSetting(m_wmSettings, WmPreferencesKeys, key));
        }
    }

    if (group == QLatin1String("org.freedesktop.appearance")) {
        if (key == QLatin1String("color-scheme")) {
            return readFdoColorScheme();
        }
        if (key == QLatin1String("accent-color")) {
            return readAccentColor();
        }
    }

    message.setDelayedReply(true);
    const QDBusMessage reply = message.createErrorReply(
            QDBusError::UnknownProperty,
            QStringLiteral("Requested setting is not supported"));
    QDBusConnection::sessionBus().send(reply);
    return {};
}

void SettingsPortal::setColorScheme(uint scheme)
{
    const uint previous = readFdoColorScheme().variant().toUInt();
    m_hasColorScheme = true;
    m_colorScheme = scheme;

    if (scheme != previous) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("color-scheme"),
                              QDBusVariant(scheme));
    }
}

void SettingsPortal::setAccentColor(const QColor &color)
{
    const QColor previous = currentAccentColor();
    m_hasAccentColor = true;
    m_accentColor = color;

    if (m_accentColor != previous) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("accent-color"),
                              readAccentColor());
    }
}

void SettingsPortal::onPaletteChanged(const QPalette &palette)
{
    Q_UNUSED(palette);
    if (!m_hasColorScheme) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("color-scheme"),
                              readFdoColorScheme());
    }
    if (!m_hasAccentColor) {
        Q_EMIT SettingChanged(QStringLiteral("org.freedesktop.appearance"),
                              QStringLiteral("accent-color"),
                              readAccentColor());
    }
}

VariantMapMap SettingsPortal::ReadAll(const QStringList &groups)
{
    qCDebug(XdgDesktopDDESetting) << "ReadAll";
    qCDebug(XdgDesktopDDESetting) << "ReadAll called with parameters:";
    qCDebug(XdgDesktopDDESetting) << "    groups: " << groups;

    VariantMapMap result;

    const auto fillGroup = [&result, &groups](const QString &group,
                                               QGSettings *settings,
                                               const QList<PassthroughKey> &keys) {
        if (!settings || !groupMatches(group, groups))
            return;
        QVariantMap map;
        const QStringList availableKeys = settings->keys();
        for (const auto &item : keys) {
            if (availableKeys.contains(item.second))
                map.insert(item.first, settings->get(item.second));
        }
        result.insert(group, map);
    };
    fillGroup(QString::fromLatin1(InterfaceGroup), m_interfaceSettings, InterfaceKeys);
    fillGroup(QString::fromLatin1(WmPreferencesGroup), m_wmSettings, WmPreferencesKeys);

    if (groupMatches(QStringLiteral("org.freedesktop.appearance"), groups)) {
        QVariantMap appearanceSettings;
        appearanceSettings.insert(QStringLiteral("color-scheme"), readFdoColorScheme().variant());
        appearanceSettings.insert(QStringLiteral("accent-color"), readAccentColor().variant());

        result.insert(QStringLiteral("org.freedesktop.appearance"), appearanceSettings);
    }
    return result;
}

QDBusVariant SettingsPortal::readFdoColorScheme() const
{
    if (m_hasColorScheme)
        return QDBusVariant(m_colorScheme);

    const QPalette palette = QApplication::palette();
    const int windowBackgroundGray = qGray(palette.window().color().rgb());

    uint result = NoPreference; // no preference

    if (windowBackgroundGray < 192) {
        result = PreferDark; // prefer dark
    } else {
        result = PreferLight; // prefer light
    }

    return QDBusVariant(result);
}

QColor SettingsPortal::paletteAccentColor() const
{
    return qGuiApp->palette().highlight().color();
}

QColor SettingsPortal::currentAccentColor() const
{
    return m_hasAccentColor ? m_accentColor : paletteAccentColor();
}

QDBusVariant SettingsPortal::readAccentColor() const
{
    const QColor accent = currentAccentColor();
    return QDBusVariant(
            AccentColorArray{ accent.redF(), accent.greenF(), accent.blueF() });
}
