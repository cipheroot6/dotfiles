#include "backend.hpp"
#include "shortcut_utils.hpp"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryFile>
#include <QVariant>
#include <QVariantList>

namespace {
using namespace DynamicIslandConfigUtils;

constexpr auto shortcutBindingsKey = "shortcutBindings";
constexpr auto colorSchemeKey = "appearance/colorScheme";

QString configAppSettingsPath()
{
    return configHome() + QStringLiteral("/dynamic-island/config-app.ini");
}

QString normalizedColorScheme(const QString &colorScheme)
{
    return colorScheme.trimmed().compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("dark")
        : QStringLiteral("light");
}

QString dataHome()
{
    const QByteArray xdgDataHome = qgetenv("XDG_DATA_HOME");
    if (!xdgDataHome.isEmpty())
        return QString::fromLocal8Bit(xdgDataHome);

    return QDir::homePath() + QStringLiteral("/.local/share");
}

QStringList dataDirectories()
{
    QStringList directories{dataHome()};
    const QString configured = QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS"));
    const QStringList systemDirectories = (configured.isEmpty()
        ? QStringLiteral("/usr/local/share:/usr/share")
        : configured).split(u':', Qt::SkipEmptyParts);

    for (const QString &directory : systemDirectories) {
        if (!directories.contains(directory))
            directories.append(directory);
    }
    return directories;
}

QString desktopFileForId(QString desktopId)
{
    desktopId = desktopId.trimmed();
    if (desktopId.isEmpty())
        return QString();
    if (!desktopId.endsWith(QStringLiteral(".desktop")))
        desktopId.append(QStringLiteral(".desktop"));

    for (const QString &directory : dataDirectories()) {
        const QString candidate = QDir(directory).filePath(QStringLiteral("applications/") + desktopId);
        if (QFileInfo(candidate).isFile())
            return candidate;
    }
    return QString();
}

QString desktopEntryName(const QString &desktopId)
{
    const QString desktopFile = desktopFileForId(desktopId);
    if (desktopFile.isEmpty())
        return desktopId;

    QSettings settings(desktopFile, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("Desktop Entry"));
    const QString name = settings.value(QStringLiteral("Name")).toString().trimmed();
    return name.isEmpty() ? desktopId : name;
}

QVariantList applicationLauncherFavoriteIds(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return {};

    const QVariant value = document.object().value(QStringLiteral("favoriteIds")).toVariant();
    return value.toList();
}

QString expandedPath(const QString &path)
{
    return path.startsWith(QStringLiteral("~/")) ? QDir::homePath() + path.sliced(1) : path;
}

bool desktopEnvironmentContains(const QString &desktopNames, const QString &desktop)
{
    const QStringList names = desktopNames.split(u':', Qt::SkipEmptyParts);
    for (const QString &name : names) {
        if (name.trimmed().compare(desktop, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

UserConfigMap toUserConfigMap(const QVariantMap &userConfig){
    UserConfigMap result;
    result.reserve(static_cast<std::size_t>(userConfig.size()));

    for (auto it = userConfig.cbegin(); it != userConfig.cend(); ++it)
        result.emplace(it.key(), it.value());

    return result;
}
}

std::size_t QStringHash::operator()(const QString &key) const noexcept{
    return static_cast<std::size_t>(qHash(key));
}

Backend::Backend(QObject *parent)
    : QObject(parent)
    , m_userConfigPath(configHome() + QStringLiteral("/dynamic-island/userconfig.json"))
{
    migrateLegacyConfigDir(configHome());
    QSettings settings(configAppSettingsPath(), QSettings::IniFormat);
    m_colorScheme = normalizedColorScheme(
        settings.value(QString::fromLatin1(colorSchemeKey), QStringLiteral("light")).toString());
    load();
}

QString Backend::userConfigPath() const{
    return m_userConfigPath;
}

QString Backend::errorString() const{
    return m_errorString;
}

QVariantMap Backend::userConfig() const{
    return toVariantMap();
}

QString Backend::colorScheme() const{
    return m_colorScheme;
}

void Backend::setColorScheme(const QString &colorScheme){
    const QString normalized = normalizedColorScheme(colorScheme);
    if (m_colorScheme == normalized)
        return;

    m_colorScheme = normalized;
    QSettings settings(configAppSettingsPath(), QSettings::IniFormat);
    settings.setValue(QString::fromLatin1(colorSchemeKey), m_colorScheme);
    settings.sync();
    emit colorSchemeChanged();
}

bool Backend::save(const QVariantMap &userConfig){
    const QFileInfo configInfo(m_userConfigPath);
    QDir directory(configInfo.absolutePath());
    if (!directory.exists() && !QDir().mkpath(configInfo.absolutePath())) {
        setErrorString(QStringLiteral("Could not create %1").arg(configInfo.absolutePath()));
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromVariant(userConfig);
    if (!document.isObject()) {
        setErrorString(QStringLiteral("User config must be a JSON object."));
        return false;
    }

    QSaveFile file(m_userConfigPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2").arg(m_userConfigPath, file.errorString()));
        return false;
    }

    file.write(document.toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2").arg(m_userConfigPath, file.errorString()));
        return false;
    }

    setUserConfig(userConfig);
    setErrorString(QString());
    return true;
}

bool Backend::copyToClipboard(const QString &text){
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard) {
        setErrorString(QStringLiteral("Clipboard is not available."));
        return false;
    }

    clipboard->setText(text);
    setErrorString(QString());
    return true;
}

QVariantList Backend::shortcutBindings() const{
    const bool includeWorkspaceOverview = supportsWorkspaceOverview();
    QVariantList bindings = defaultShortcutBindings();
    const auto it = m_userConfig.find(QString::fromLatin1(shortcutBindingsKey));
    if (it != m_userConfig.end())
        bindings = mergedShortcutBindings(bindings, it->second.toList());

    return filteredShortcutBindingsForCapabilities(
        bindings,
        includeWorkspaceOverview);
}

QString Backend::currentCompositor() const{
    const QString requested = envWithLegacyFallback("DYNAMIC_ISLAND_COMPOSITOR", "TIDE_ISLAND_COMPOSITOR").trimmed().toLower();
    if (requested == QStringLiteral("niri"))
        return QStringLiteral("niri");
    if (requested == QStringLiteral("hypr") || requested == QStringLiteral("hyprland"))
        return QStringLiteral("hyprland");

    if (desktopEnvironmentContains(
            QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")),
            QStringLiteral("niri"))) {
        return QStringLiteral("niri");
    }

    if (desktopEnvironmentContains(
            QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")),
            QStringLiteral("hyprland"))) {
        return QStringLiteral("hyprland");
    }

    if (!qEnvironmentVariableIsEmpty("NIRI_SOCKET"))
        return QStringLiteral("niri");

    return QStringLiteral("hyprland");
}

QString Backend::compositorDisplayName() const{
    return currentCompositor() == QStringLiteral("niri")
        ? QStringLiteral("niri")
        : QStringLiteral("Hyprland");
}

bool Backend::supportsWorkspaceOverview() const{
    return currentCompositor() == QStringLiteral("hyprland");
}

bool Backend::supportsHyprlandShortcutSnippets() const{
    return currentCompositor() == QStringLiteral("hyprland");
}

bool Backend::supportsNiriShortcutSnippets() const{
    return currentCompositor() != QStringLiteral("hyprland");
}

QString Backend::nightLightBackendName() const{
    return currentCompositor() == QStringLiteral("hyprland")
        ? QStringLiteral("hyprsunset")
        : QStringLiteral("gammastep");
}

QString Backend::niriConfigCommands() const{
    return niriConfigForBindings(filteredShortcutBindingsForCapabilities(
        normalizedShortcutBindings(shortcutBindings()),
        false));
}

bool Backend::niriShortcutBindingsNeedApply() const{
    if (!QFileInfo::exists(niriConfigPath()))
        return false;

    const QVariantList bindings = filteredShortcutBindingsForCapabilities(
        normalizedShortcutBindings(shortcutBindings()),
        false);
    QFile managedConfig(managedNiriShortcutConfigPath());
    if (!managedConfig.open(QIODevice::ReadOnly | QIODevice::Text)
        || QString::fromUtf8(managedConfig.readAll()) != niriConfigForBindings(bindings)) {
        return true;
    }

    QFile compositorConfig(niriConfigPath());
    if (!compositorConfig.open(QIODevice::ReadOnly | QIODevice::Text))
        return true;

    const QString includeLine = QStringLiteral("include %1").arg(kdlQuote(managedNiriShortcutConfigPath()));
    const QStringList lines = QString::fromUtf8(compositorConfig.readAll()).split(u'\n');
    for (const QString &line : lines) {
        if (line.trimmed() == includeLine)
            return false;
    }

    return true;
}

bool Backend::ensureNiriShortcutBindings(){
    if (!QFileInfo::exists(niriConfigPath())) {
        setErrorString(QStringLiteral("Niri config does not exist: %1").arg(niriConfigPath()));
        return false;
    }

    const QVariantList bindings = filteredShortcutBindingsForCapabilities(
        normalizedShortcutBindings(shortcutBindings()),
        false);
    if (bindings.isEmpty()) {
        setErrorString(QStringLiteral("Niri shortcut bindings are empty."));
        return false;
    }

    if (!installManagedNiriShortcutConfig(bindings))
        return false;

    setErrorString(QString());
    return true;
}

bool Backend::applyShortcutBindings(const QVariantList &shortcutBindings){
    const bool includeWorkspaceOverview = supportsWorkspaceOverview();
    const QVariantList updates = normalizedShortcutBindings(shortcutBindings);
    if (updates.isEmpty()) {
        setErrorString(QStringLiteral("Shortcut bindings are empty."));
        return false;
    }

    QVariantList savedBindings = defaultShortcutBindings();
    const auto savedIt = m_userConfig.find(QString::fromLatin1(shortcutBindingsKey));
    if (savedIt != m_userConfig.end())
        savedBindings = mergedShortcutBindings(savedBindings, savedIt->second.toList());
    const QVariantList completeBindings = mergedShortcutBindings(savedBindings, updates);
    const QVariantList compositorBindings = filteredShortcutBindingsForCapabilities(
        completeBindings,
        includeWorkspaceOverview);

    QVariantMap data = toVariantMap();
    data.insert(QString::fromLatin1(shortcutBindingsKey), completeBindings);

    if (!save(data))
        return false;

    if (currentCompositor() == QStringLiteral("niri"))
        return ensureNiriShortcutBindings();

    if (QFileInfo::exists(niriConfigPath()) && !ensureNiriShortcutBindings())
        return false;

    if (!writeManagedShortcutConfig(compositorBindings))
        return false;

    if (!ensureManagedShortcutSource())
        return false;

    if (hyprlandUsesLuaConfig() && !writeManagedShortcutLuaConfig(compositorBindings))
        return false;

    if (!reloadHyprland()) {
        setErrorString(QStringLiteral("Saved shortcuts, but Hyprland did not reload. Run hyprctl reload or restart Hyprland."));
        return false;
    }

    setErrorString(QString());
    return true;
}

QString Backend::applicationLauncherFavoritesPath() const{
    return configHome() + QStringLiteral("/dynamic-island/application-launcher.json");
}

QVariantList Backend::applicationLauncherFavoriteEntries() const{
    QVariantList entries;
    QStringList seenIds;
    for (const QVariant &value : applicationLauncherFavoriteIds(applicationLauncherFavoritesPath())) {
        const QString id = value.toString().trimmed();
        if (id.isEmpty() || seenIds.contains(id))
            continue;

        seenIds.append(id);
        entries.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), desktopEntryName(id)},
        });
    }
    return entries;
}

bool Backend::saveApplicationLauncherFavorites(const QVariantList &favoriteIds){
    QVariantList normalizedIds;
    QStringList seenIds;
    for (const QVariant &value : favoriteIds) {
        const QString id = value.toString().trimmed();
        if (id.isEmpty() || seenIds.contains(id))
            continue;
        seenIds.append(id);
        normalizedIds.append(id);
    }

    const QFileInfo configInfo(applicationLauncherFavoritesPath());
    if (!QDir().mkpath(configInfo.absolutePath())) {
        setErrorString(QStringLiteral("Could not create %1").arg(configInfo.absolutePath()));
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromVariant(QVariantMap{
        {QStringLiteral("favoriteIds"), normalizedIds},
    });
    QSaveFile file(configInfo.absoluteFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2")
            .arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    file.write(document.toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2")
            .arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    setErrorString(QString());
    return true;
}

QString Backend::ipcCommandPrefix() const{
    return ipcShortcutPrefix();
}

bool Backend::toggleApplicationLauncher(){
    const bool started = QProcess::startDetached(
        resolvedQuickshellPath(),
        {
            QStringLiteral("ipc"),
            QStringLiteral("--any-display"),
            QStringLiteral("-p"),
            resolvedIslandQmlPath(),
            QStringLiteral("call"),
            QStringLiteral("dynamic_island"),
            QStringLiteral("toggleApplicationLauncher"),
        });
    setErrorString(started ? QString() : QStringLiteral("Could not start the application launcher command."));
    return started;
}

QString Backend::hyprlandConfigPath() const{
    const QString override = envWithLegacyFallback("DYNAMIC_ISLAND_HYPRLAND_CONFIG", "TIDE_ISLAND_HYPRLAND_CONFIG");
    if (!override.isEmpty())
        return expandedPath(override);

    return configHome() + QStringLiteral("/hypr/hyprland.conf");
}

QString Backend::hyprlandLuaConfigPath() const{
    const QString override = envWithLegacyFallback("DYNAMIC_ISLAND_HYPRLAND_LUA_CONFIG", "TIDE_ISLAND_HYPRLAND_LUA_CONFIG");
    if (!override.isEmpty())
        return expandedPath(override);

    return configHome() + QStringLiteral("/hypr/hyprland.lua");
}

QString Backend::niriConfigPath() const{
    const QString override = envWithLegacyFallback("DYNAMIC_ISLAND_NIRI_CONFIG", "TIDE_ISLAND_NIRI_CONFIG");
    if (!override.isEmpty())
        return expandedPath(override);

    const QString niriConfig = QString::fromLocal8Bit(qgetenv("NIRI_CONFIG"));
    if (!niriConfig.isEmpty())
        return expandedPath(niriConfig);

    return configHome() + QStringLiteral("/niri/config.kdl");
}

QString Backend::managedShortcutConfigPath() const{
    return configHome() + QStringLiteral("/dynamic-island/hyprland-shortcuts.conf");
}

QString Backend::managedNiriShortcutConfigPath() const{
    return configHome() + QStringLiteral("/dynamic-island/niri-shortcuts.kdl");
}

bool Backend::writeManagedShortcutConfig(const QVariantList &shortcutBindings){
    const QFileInfo configInfo(managedShortcutConfigPath());
    if (!QDir().mkpath(configInfo.absolutePath())) {
        setErrorString(QStringLiteral("Could not create %1").arg(configInfo.absolutePath()));
        return false;
    }

    QStringList lines;
    lines.append(QStringLiteral("# Generated by Dynamic Island. Edit shortcuts in the Dynamic Island config app."));
    lines.append(QStringLiteral("# These binds call Quickshell IPC; the same commands can be reused in scripts."));
    lines.append(QStringLiteral("# Island command: island toggle."));
    for (const QVariant &value : shortcutBindings) {
        const ShortcutBinding binding = bindingFromVariant(value);
        if (binding.key.isEmpty())
            continue;
        lines.append(hyprlandConfBindLine(binding));
    }
    lines.append(QString());

    QSaveFile file(configInfo.absoluteFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2").arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    file.write(lines.join(u'\n').toUtf8());
    if (!file.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2").arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    return true;
}

bool Backend::hyprlandUsesLuaConfig() const{
    if (!QFileInfo::exists(hyprlandLuaConfigPath()))
        return false;

    QProcess process;
    process.setProgram(QStringLiteral("hyprctl"));
    process.setArguments({QStringLiteral("binds")});
    process.start();
    if (!process.waitForFinished(3000)
        || process.exitStatus() != QProcess::NormalExit
        || process.exitCode() != 0) {
        return false;
    }

    return process.readAllStandardOutput().contains("dispatcher: __lua");
}

bool Backend::writeManagedShortcutLuaConfig(const QVariantList &shortcutBindings){
    const QFileInfo configInfo(hyprlandLuaConfigPath());
    QFile input(configInfo.absoluteFilePath());
    if (!input.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not read %1: %2")
            .arg(configInfo.absoluteFilePath(), input.errorString()));
        return false;
    }

    QString config = QString::fromUtf8(input.readAll());
    input.close();
    const QString block = hyprlandLuaShortcutBlock(shortcutBindings);
    const QString beginMarker = QStringLiteral("-- Dynamic Island shortcuts: begin (managed by Dynamic Island Config App).");
    const QString endMarker = QStringLiteral("-- Dynamic Island shortcuts: end.");

    const qsizetype begin = config.indexOf(beginMarker);
    const qsizetype end = begin < 0 ? -1 : config.indexOf(endMarker, begin);
    if (begin >= 0 && end >= 0) {
        config.replace(begin, end + endMarker.size() - begin, block);
    } else {
        const QRegularExpression legacyPattern(
            QStringLiteral("(?ms)^-- Dynamic Island shortcuts\\..*?(?=^for i = 1, 10 do)"));
        const QRegularExpressionMatch legacyMatch = legacyPattern.match(config);
        if (legacyMatch.hasMatch()) {
            config.replace(legacyMatch.capturedStart(), legacyMatch.capturedLength(), block + QStringLiteral("\n\n"));
        } else {
            if (!config.endsWith(u'\n'))
                config.append(u'\n');
            config.append(u'\n');
            config.append(block);
            config.append(u'\n');
        }
    }

    QSaveFile output(configInfo.absoluteFilePath());
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2")
            .arg(configInfo.absoluteFilePath(), output.errorString()));
        return false;
    }
    output.write(config.toUtf8());
    if (!output.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2")
            .arg(configInfo.absoluteFilePath(), output.errorString()));
        return false;
    }

    return true;
}

bool Backend::installManagedNiriShortcutConfig(const QVariantList &shortcutBindings){
    const QFileInfo mainConfigInfo(niriConfigPath());
    QFile mainConfig(mainConfigInfo.absoluteFilePath());
    if (!mainConfig.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not read %1: %2").arg(mainConfigInfo.absoluteFilePath(), mainConfig.errorString()));
        return false;
    }
    const QString existingMainConfig = QString::fromUtf8(mainConfig.readAll());

    const QFileInfo managedConfigInfo(managedNiriShortcutConfigPath());
    if (!QDir().mkpath(managedConfigInfo.absolutePath())) {
        setErrorString(QStringLiteral("Could not create %1").arg(managedConfigInfo.absolutePath()));
        return false;
    }

    const QByteArray managedConfigContents = niriConfigForBindings(shortcutBindings).toUtf8();
    QTemporaryFile candidateManagedConfig(
        managedConfigInfo.absolutePath() + QStringLiteral("/.niri-shortcuts-XXXXXX.kdl"));
    candidateManagedConfig.setAutoRemove(true);
    if (!candidateManagedConfig.open()) {
        setErrorString(QStringLiteral("Could not create a temporary niri shortcut config."));
        return false;
    }
    candidateManagedConfig.write(managedConfigContents);
    candidateManagedConfig.flush();

    const QString legacyManagedPath = configHome() + QStringLiteral("/tide-island/niri-shortcuts.kdl");
    const QString managedIncludeLine = QStringLiteral("include %1").arg(kdlQuote(managedConfigInfo.absoluteFilePath()));
    const QString legacyIncludeLine = QStringLiteral("include %1").arg(kdlQuote(legacyManagedPath));
    const QString candidateIncludeLine = QStringLiteral("include %1").arg(kdlQuote(candidateManagedConfig.fileName()));
    const QStringList existingLines = existingMainConfig.split(u'\n');
    QStringList validationLines;
    validationLines.reserve(existingLines.size() + 3);
    bool includePresent = false;
    bool legacyIncludeReplaced = false;
    for (const QString &line : existingLines) {
        const QString trimmed = line.trimmed();
        if (trimmed == managedIncludeLine || trimmed == legacyIncludeLine) {
            includePresent = includePresent || trimmed == managedIncludeLine;
            legacyIncludeReplaced = legacyIncludeReplaced || trimmed == legacyIncludeLine;
            validationLines.append(candidateIncludeLine);
        } else {
            validationLines.append(line);
        }
    }
    if (!includePresent && !legacyIncludeReplaced) {
        if (!validationLines.isEmpty() && !validationLines.last().trimmed().isEmpty())
            validationLines.append(QString());
        validationLines.append(QStringLiteral("// Dynamic Island shortcut bindings"));
        validationLines.append(candidateIncludeLine);
    }

    QString validationConfig = validationLines.join(u'\n');
    if (!validationConfig.endsWith(u'\n'))
        validationConfig.append(u'\n');
    if (!validateNiriConfig(validationConfig))
        return false;

    QSaveFile managedConfig(managedConfigInfo.absoluteFilePath());
    if (!managedConfig.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2").arg(managedConfigInfo.absoluteFilePath(), managedConfig.errorString()));
        return false;
    }
    managedConfig.write(managedConfigContents);
    if (!managedConfig.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2").arg(managedConfigInfo.absoluteFilePath(), managedConfig.errorString()));
        return false;
    }

    if (includePresent && !legacyIncludeReplaced)
        return true;

    QStringList outputLines;
    outputLines.reserve(existingLines.size() + 3);
    bool wroteInclude = false;
    for (const QString &line : existingLines) {
        const QString trimmed = line.trimmed();
        if (trimmed == legacyIncludeLine || trimmed == managedIncludeLine) {
            if (!wroteInclude) {
                outputLines.append(managedIncludeLine);
                wroteInclude = true;
            }
            continue;
        }
        outputLines.append(line);
    }
    if (!wroteInclude) {
        if (!outputLines.isEmpty() && !outputLines.last().trimmed().isEmpty())
            outputLines.append(QString());
        outputLines.append(QStringLiteral("// Dynamic Island shortcut bindings"));
        outputLines.append(managedIncludeLine);
    }
    QString output = outputLines.join(u'\n');
    if (!output.endsWith(u'\n'))
        output.append(u'\n');

    QSaveFile outputConfig(mainConfigInfo.absoluteFilePath());
    if (!outputConfig.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2").arg(mainConfigInfo.absoluteFilePath(), outputConfig.errorString()));
        return false;
    }
    outputConfig.write(output.toUtf8());
    if (!outputConfig.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2").arg(mainConfigInfo.absoluteFilePath(), outputConfig.errorString()));
        return false;
    }

    return true;
}

bool Backend::ensureManagedShortcutSource(){
    const QFileInfo configInfo(hyprlandConfigPath());
    if (!QDir().mkpath(configInfo.absolutePath())) {
        setErrorString(QStringLiteral("Could not create %1").arg(configInfo.absolutePath()));
        return false;
    }

    QString existing;
    QFile input(configInfo.absoluteFilePath());
    if (input.exists()) {
        if (!input.open(QIODevice::ReadOnly | QIODevice::Text)) {
            setErrorString(QStringLiteral("Could not read %1: %2").arg(configInfo.absoluteFilePath(), input.errorString()));
            return false;
        }
        existing = QString::fromUtf8(input.readAll());
    }

    const QString sourcePath = managedShortcutConfigPath();
    const QString sourceLine = QStringLiteral("source = %1").arg(sourcePath);
    const QString legacySourceLine = QStringLiteral("source = %1").arg(configHome() + QStringLiteral("/tide-island/hyprland-shortcuts.conf"));
    const QStringList inputLines = existing.split(u'\n');
    QStringList outputLines;
    outputLines.reserve(inputLines.size() + 4);

    bool sourcePresent = false;
    for (const QString &line : inputLines) {
        const QString trimmed = line.trimmed();
        if (trimmed == sourceLine) {
            sourcePresent = true;
            outputLines.append(line);
            continue;
        }
        if (trimmed == legacySourceLine)
            continue;

        if (trimmed.contains(ipcShortcutPrefix())
            || trimmed.contains(QString::fromLatin1(legacyAnyDisplayDynamicShortcutPrefix))
            || trimmed.contains(QString::fromLatin1(legacyDynamicShortcutPrefix))
            || trimmed.contains(QString::fromLatin1(legacyAnyDisplayTideShortcutPrefix))
            || trimmed.contains(QString::fromLatin1(legacyTideShortcutPrefix)))
            continue;
        if (trimmed == QStringLiteral("# Dynamic Island shortcuts")
            || trimmed == QStringLiteral("# Dynamic Island shortcut bindings")
            || trimmed.contains(QStringLiteral("~/.config/tide-island/hyprland-shortcuts.conf")))
            continue;

        outputLines.append(line);
    }

    if (!sourcePresent) {
        if (!outputLines.isEmpty() && !outputLines.last().trimmed().isEmpty())
            outputLines.append(QString());
        outputLines.append(QStringLiteral("# Dynamic Island shortcut bindings"));
        outputLines.append(QStringLiteral("# Generated binds are stored in ~/.config/dynamic-island/hyprland-shortcuts.conf."));
        outputLines.append(QStringLiteral("# They call Quickshell IPC and can also be reused from your own scripts."));
        outputLines.append(sourceLine);
    }

    QString output = outputLines.join(u'\n');
    if (!output.endsWith(u'\n'))
        output.append(u'\n');

    QSaveFile file(configInfo.absoluteFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        setErrorString(QStringLiteral("Could not write %1: %2").arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    file.write(output.toUtf8());
    if (!file.commit()) {
        setErrorString(QStringLiteral("Could not save %1: %2").arg(configInfo.absoluteFilePath(), file.errorString()));
        return false;
    }

    return true;
}

bool Backend::reloadHyprland(){
    QProcess process;
    process.setProgram(QStringLiteral("hyprctl"));
    process.setArguments({QStringLiteral("reload")});
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start();
    return process.waitForFinished(5000)
        && process.exitStatus() == QProcess::NormalExit
        && process.exitCode() == 0;
}

bool Backend::validateNiriConfig(const QString &configText){
    const QString configDirectory = QFileInfo(niriConfigPath()).absolutePath();
    QTemporaryFile tempFile(configDirectory + QStringLiteral("/.dynamic-island-niri-validate-XXXXXX.kdl"));
    tempFile.setAutoRemove(true);
    if (!tempFile.open()) {
        setErrorString(QStringLiteral("Could not create a temporary niri config for validation."));
        return false;
    }

    tempFile.write(configText.toUtf8());
    tempFile.flush();

    QProcess process;
    process.setProgram(QStringLiteral("niri"));
    process.setArguments({QStringLiteral("validate"), QStringLiteral("-c"), tempFile.fileName()});
    process.start();
    if (!process.waitForStarted(3000)) {
        setErrorString(QStringLiteral("Could not run niri validate. Install niri or check PATH."));
        return false;
    }

    if (!process.waitForFinished(5000)) {
        process.kill();
        process.waitForFinished(1000);
        setErrorString(QStringLiteral("niri validate timed out."));
        return false;
    }

    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QString output = QString::fromUtf8(process.readAllStandardError()).trimmed();
        if (output.isEmpty())
            output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        if (output.isEmpty())
            output = QStringLiteral("niri validate failed.");
        setErrorString(output);
        return false;
    }

    return true;
}

void Backend::load(){
    QFile file(m_userConfigPath);
    if (!file.exists()) {
        setUserConfig({});
        setErrorString(QString());
        return;
    }

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setUserConfig({});
        setErrorString(QStringLiteral("Could not read %1: %2").arg(m_userConfigPath, file.errorString()));
        return;
    }

    const QByteArray contents = file.readAll();
    if (contents.trimmed().isEmpty()) {
        setUserConfig({});
        setErrorString(QString());
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(stripJsonComments(contents), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        setUserConfig({});
        setErrorString(QStringLiteral("Invalid JSON in %1 at offset %2: %3")
            .arg(m_userConfigPath)
            .arg(parseError.offset)
            .arg(parseError.errorString()));
        return;
    }

    if (!document.isObject()) {
        setUserConfig({});
        setErrorString(QStringLiteral("Invalid JSON in %1: root value must be an object.").arg(m_userConfigPath));
        return;
    }

    setUserConfig(document.object().toVariantMap());
    setErrorString(QString());
}

void Backend::setErrorString(const QString &errorString){
    if (m_errorString == errorString)
        return;

    m_errorString = errorString;
    emit errorStringChanged();
}

QVariantMap Backend::toVariantMap() const{
    QVariantMap result;
    for (const auto &[key, value] : m_userConfig)
        result.insert(key, value);
    return result;
}

void Backend::setUserConfig(const QVariantMap &userConfig){
    m_userConfig = toUserConfigMap(userConfig);
}
