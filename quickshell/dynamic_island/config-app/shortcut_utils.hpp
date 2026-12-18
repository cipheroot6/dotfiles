#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace DynamicIslandConfigUtils {

constexpr auto legacyTideShortcutPrefix = "/usr/bin/quickshell ipc -p /usr/share/tide-island call ";
constexpr auto legacyAnyDisplayTideShortcutPrefix = "/usr/bin/quickshell ipc --any-display -p /usr/share/tide-island call ";
constexpr auto legacyDynamicShortcutPrefix = "/usr/bin/quickshell ipc -p /usr/share/dynamic-island call ";
constexpr auto legacyAnyDisplayDynamicShortcutPrefix = "/usr/bin/quickshell ipc --any-display -p /usr/share/dynamic-island call ";

struct ShortcutBinding {
    QString mods;
    QString key;
    QString target;
    QString method;
};

QString configHome();
QString envWithLegacyFallback(const char *primary, const char *legacy);
void migrateLegacyConfigDir(const QString &configRoot);
QString resolvedQuickshellPath();
QString resolvedIslandQmlPath();
QString ipcShortcutPrefix();

QVariantList defaultShortcutBindings();
ShortcutBinding bindingFromVariant(const QVariant &value);
QVariantList filteredShortcutBindingsForCapabilities(const QVariantList &shortcutBindings, bool includeWorkspaceOverview);
QVariantList normalizedShortcutBindings(const QVariantList &shortcutBindings);
QVariantList mergedShortcutBindings(const QVariantList &baseBindings, const QVariantList &updates);

QString kdlQuote(QString value);
QString hyprlandConfBindLine(const ShortcutBinding &binding);
QString hyprlandLuaShortcutBlock(const QVariantList &shortcutBindings);
QString niriConfigForBindings(const QVariantList &shortcutBindings);
QByteArray stripJsonComments(const QByteArray &input);

} // namespace DynamicIslandConfigUtils
