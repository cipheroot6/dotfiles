#include "shortcut_utils.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace DynamicIslandConfigUtils {
namespace {
constexpr auto fallbackQuickshellPath = "/usr/bin/quickshell";
constexpr auto fallbackIslandQmlPath = "/usr/share/dynamic-island";

void migrateLegacyFileIfMissing(const QString &legacyPath, const QString &targetPath)
{
    if (QFileInfo::exists(targetPath) || !QFileInfo::exists(legacyPath))
        return;

    QFile source(legacyPath);
    if (!source.open(QIODevice::ReadOnly))
        return;

    const QFileInfo targetInfo(targetPath);
    if (!QDir().mkpath(targetInfo.absolutePath()))
        return;

    QSaveFile dest(targetPath);
    if (!dest.open(QIODevice::WriteOnly))
        return;
    dest.write(source.readAll());
    dest.commit();
}

QVariantMap shortcutMap(const QString &mods, const QString &key, const QString &target, const QString &method)
{
    return {
        {QStringLiteral("mods"), mods},
        {QStringLiteral("key"), key},
        {QStringLiteral("target"), target},
        {QStringLiteral("method"), method},
    };
}

bool isOverviewBinding(const ShortcutBinding &binding)
{
    return binding.target.compare(QStringLiteral("overview"), Qt::CaseInsensitive) == 0;
}

bool isIslandBinding(const ShortcutBinding &binding)
{
    return binding.target.compare(QStringLiteral("island"), Qt::CaseInsensitive) == 0;
}

QString cleanShortcutPart(const QVariant &value)
{
    QString text = value.toString().trimmed();
    text.replace(u'\n', u' ');
    text.replace(u'\r', u' ');
    text.replace(u',', u' ');
    return text.simplified();
}

ShortcutBinding migratedShortcutBinding(ShortcutBinding binding)
{
    if (binding.target.compare(QStringLiteral("tide"), Qt::CaseInsensitive) == 0)
        binding.target = QStringLiteral("dynamic_island");

    if (isIslandBinding(binding)
        && binding.method.compare(QStringLiteral("toggle"), Qt::CaseInsensitive) == 0
        && binding.mods.compare(QStringLiteral("SUPER"), Qt::CaseInsensitive) == 0
        && binding.key.compare(QStringLiteral("I"), Qt::CaseInsensitive) == 0) {
        binding.key = QStringLiteral("F");
    }

    if (binding.target.compare(QStringLiteral("dynamic_island"), Qt::CaseInsensitive) == 0
        && binding.method.compare(QStringLiteral("showLyrics"), Qt::CaseInsensitive) == 0
        && binding.mods.compare(QStringLiteral("SUPER"), Qt::CaseInsensitive) == 0
        && binding.key.compare(QStringLiteral("right"), Qt::CaseInsensitive) == 0) {
        binding.method = QStringLiteral("swipeRight");
    }

    if (binding.target.compare(QStringLiteral("dynamic_island"), Qt::CaseInsensitive) == 0
        && binding.method.compare(QStringLiteral("showCustom"), Qt::CaseInsensitive) == 0
        && binding.mods.compare(QStringLiteral("SUPER"), Qt::CaseInsensitive) == 0
        && binding.key.compare(QStringLiteral("left"), Qt::CaseInsensitive) == 0) {
        binding.method = QStringLiteral("swipeLeft");
    }

    return binding;
}

QString shortcutIdentity(const ShortcutBinding &binding)
{
    return binding.target.toLower() + u':' + binding.method.toLower();
}

QString shortcutCommand(const ShortcutBinding &binding)
{
    return ipcShortcutPrefix() + binding.target + u' ' + binding.method;
}

QStringList shortcutCommandArgs(const ShortcutBinding &binding)
{
    return {
        resolvedQuickshellPath(),
        QStringLiteral("ipc"),
        QStringLiteral("--any-display"),
        QStringLiteral("-p"),
        resolvedIslandQmlPath(),
        QStringLiteral("call"),
        binding.target,
        binding.method,
    };
}

QString niriModifierName(const QString &modifier)
{
    const QString normalized = modifier.trimmed().toUpper();
    if (normalized == QStringLiteral("SUPER") || normalized == QStringLiteral("MOD"))
        return QStringLiteral("Super");
    if (normalized == QStringLiteral("CTRL") || normalized == QStringLiteral("CONTROL"))
        return QStringLiteral("Ctrl");
    if (normalized == QStringLiteral("ALT"))
        return QStringLiteral("Alt");
    if (normalized == QStringLiteral("SHIFT"))
        return QStringLiteral("Shift");
    return modifier.trimmed();
}

QString niriKeyName(const QString &key)
{
    const QString normalized = key.trimmed();
    const QString lower = normalized.toLower();
    const QString upper = normalized.toUpper();

    if (upper == QStringLiteral("TAB"))
        return QStringLiteral("Tab");
    if (lower == QStringLiteral("left"))
        return QStringLiteral("Left");
    if (lower == QStringLiteral("right"))
        return QStringLiteral("Right");
    if (lower == QStringLiteral("up"))
        return QStringLiteral("Up");
    if (lower == QStringLiteral("down"))
        return QStringLiteral("Down");
    if (lower == QStringLiteral("space"))
        return QStringLiteral("space");
    if (lower == QStringLiteral("return") || lower == QStringLiteral("enter"))
        return QStringLiteral("Return");
    if (lower == QStringLiteral("backspace"))
        return QStringLiteral("BackSpace");
    if (lower == QStringLiteral("delete"))
        return QStringLiteral("Delete");
    if (lower == QStringLiteral("insert"))
        return QStringLiteral("Insert");
    if (lower == QStringLiteral("home"))
        return QStringLiteral("Home");
    if (lower == QStringLiteral("end"))
        return QStringLiteral("End");
    if (lower == QStringLiteral("page_up"))
        return QStringLiteral("Page_Up");
    if (lower == QStringLiteral("page_down"))
        return QStringLiteral("Page_Down");

    return normalized;
}

QString niriBindChord(ShortcutBinding binding)
{
    QStringList parts;
    binding.mods.replace(u'+', u' ');
    const QStringList mods = binding.mods.split(u' ', Qt::SkipEmptyParts);
    for (const QString &modifier : mods) {
        const QString name = niriModifierName(modifier);
        if (!name.isEmpty())
            parts.append(name);
    }

    const QString key = niriKeyName(binding.key);
    if (!key.isEmpty())
        parts.append(key);

    return parts.join(u'+');
}

QString niriSpawnLine(const ShortcutBinding &binding)
{
    QStringList quotedArgs;
    const QStringList args = shortcutCommandArgs(binding);
    quotedArgs.reserve(args.size());
    for (const QString &arg : args)
        quotedArgs.append(kdlQuote(arg));

    return QStringLiteral("    %1 { spawn %2; }").arg(niriBindChord(binding), quotedArgs.join(u' '));
}
} // namespace

QString configHome()
{
    const QByteArray xdgConfigHome = qgetenv("XDG_CONFIG_HOME");
    if (!xdgConfigHome.isEmpty())
        return QString::fromLocal8Bit(xdgConfigHome);

    return QDir::homePath() + QStringLiteral("/.config");
}

QString envWithLegacyFallback(const char *primary, const char *legacy)
{
    const QString value = QString::fromLocal8Bit(qgetenv(primary));
    if (!value.trimmed().isEmpty())
        return value;
    return legacy ? QString::fromLocal8Bit(qgetenv(legacy)) : QString();
}

void migrateLegacyConfigDir(const QString &configRoot)
{
    const QString legacyDir = configRoot + QStringLiteral("/tide-island/");
    const QString targetDir = configRoot + QStringLiteral("/dynamic-island/");
    if (!QFileInfo::exists(legacyDir))
        return;

    for (const QString &fileName : {
             QStringLiteral("userconfig.json"),
             QStringLiteral("application-launcher.json"),
             QStringLiteral("config-app.ini"),
             QStringLiteral("hyprland-shortcuts.conf"),
             QStringLiteral("niri-shortcuts.kdl"),
         }) {
        migrateLegacyFileIfMissing(legacyDir + fileName, targetDir + fileName);
    }
}

QString resolvedQuickshellPath()
{
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("quickshell"));
    return executable.isEmpty() ? QString::fromLatin1(fallbackQuickshellPath) : executable;
}

QString resolvedIslandQmlPath()
{
    const QString override = envWithLegacyFallback("DYNAMIC_ISLAND_QML_PATH", "TIDE_ISLAND_QML_PATH").trimmed();
    if (!override.isEmpty())
        return override;

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        if (QFileInfo::exists(appDir + QStringLiteral("/shell.qml")))
            return appDir;

        const QString buildParent = QDir::cleanPath(appDir + QStringLiteral("/../.."));
        if (QFileInfo::exists(buildParent + QStringLiteral("/shell.qml")))
            return buildParent;
    }

    const QString userDynamicIsland = configHome() + QStringLiteral("/quickshell/dynamic_island");
    if (QFileInfo::exists(userDynamicIsland + QStringLiteral("/shell.qml")))
        return userDynamicIsland;

    return QString::fromLatin1(fallbackIslandQmlPath);
}

QString ipcShortcutPrefix()
{
    return resolvedQuickshellPath()
        + QStringLiteral(" ipc --any-display -p ")
        + resolvedIslandQmlPath()
        + QStringLiteral(" call ");
}

QVariantList defaultShortcutBindings()
{
    return {
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("TAB"), QStringLiteral("overview"), QStringLiteral("toggle")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("right"), QStringLiteral("dynamic_island"), QStringLiteral("swipeRight")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("left"), QStringLiteral("dynamic_island"), QStringLiteral("swipeLeft")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("down"), QStringLiteral("dynamic_island"), QStringLiteral("showClock")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("T"), QStringLiteral("dynamic_island"), QStringLiteral("showTimer")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("M"), QStringLiteral("dynamic_island"), QStringLiteral("togglePlayer")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("C"), QStringLiteral("dynamic_island"), QStringLiteral("toggleControlCenter")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("P"), QStringLiteral("dynamic_island"), QStringLiteral("togglePowerMenu")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("N"), QStringLiteral("dynamic_island"), QStringLiteral("toggleNotificationCenter")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("W"), QStringLiteral("dynamic_island"), QStringLiteral("toggleWallpaperPicker")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("slash"), QStringLiteral("dynamic_island"), QStringLiteral("toggleApplicationLauncher")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("O"), QStringLiteral("dynamic_island"), QStringLiteral("toggleFileShelf")),
        shortcutMap(QStringLiteral("SUPER"), QStringLiteral("F"), QStringLiteral("island"), QStringLiteral("toggle")),
    };
}

ShortcutBinding bindingFromVariant(const QVariant &value)
{
    const QVariantMap map = value.toMap();
    return {
        cleanShortcutPart(map.value(QStringLiteral("mods"))),
        cleanShortcutPart(map.value(QStringLiteral("key"))),
        cleanShortcutPart(map.value(QStringLiteral("target"))),
        cleanShortcutPart(map.value(QStringLiteral("method"))),
    };
}

QVariantList filteredShortcutBindingsForCapabilities(const QVariantList &shortcutBindings, bool includeWorkspaceOverview)
{
    QVariantList filtered;
    for (const QVariant &value : shortcutBindings) {
        const ShortcutBinding binding = bindingFromVariant(value);
        if (!includeWorkspaceOverview && isOverviewBinding(binding))
            continue;
        filtered.append(value);
    }
    return filtered;
}

QVariantList normalizedShortcutBindings(const QVariantList &shortcutBindings)
{
    QVariantList normalized;
    for (const QVariant &value : shortcutBindings) {
        const ShortcutBinding binding = migratedShortcutBinding(bindingFromVariant(value));
        if (binding.target.isEmpty() || binding.method.isEmpty())
            continue;
        if (isIslandBinding(binding) && binding.method.compare(QStringLiteral("toggle"), Qt::CaseInsensitive) != 0)
            continue;

        normalized.append(shortcutMap(binding.mods, binding.key, binding.target, binding.method));
    }
    return normalized;
}

QVariantList mergedShortcutBindings(const QVariantList &baseBindings, const QVariantList &updates)
{
    QVariantList merged = normalizedShortcutBindings(baseBindings);
    const QVariantList normalizedUpdates = normalizedShortcutBindings(updates);

    for (const QVariant &value : normalizedUpdates) {
        const QString identity = shortcutIdentity(bindingFromVariant(value));
        bool replaced = false;
        for (qsizetype index = 0; index < merged.size(); ++index) {
            if (shortcutIdentity(bindingFromVariant(merged.at(index))) == identity) {
                merged[index] = value;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            merged.append(value);
    }

    return merged;
}

QString kdlQuote(QString value)
{
    value.replace(u'\\', QStringLiteral("\\\\"));
    value.replace(u'"', QStringLiteral("\\\""));
    value.replace(u'\n', QStringLiteral("\\n"));
    value.replace(u'\r', QStringLiteral("\\r"));
    return u'"' + value + u'"';
}

QString hyprlandConfBindLine(const ShortcutBinding &binding)
{
    return QStringLiteral("bind = %1, %2, exec, %3")
        .arg(binding.mods, binding.key, shortcutCommand(binding));
}

QString hyprlandLuaShortcutBlock(const QVariantList &shortcutBindings)
{
    QStringList lines;
    lines.append(QStringLiteral("-- Dynamic Island shortcuts: begin (managed by Dynamic Island Config App)."));
    lines.append(QStringLiteral("-- Empty shortcuts are disabled and intentionally omitted."));
    for (const QVariant &value : shortcutBindings) {
        ShortcutBinding binding = bindingFromVariant(value);
        if (binding.key.isEmpty())
            continue;

        binding.mods.replace(u'+', u' ');
        const QStringList modifiers = binding.mods.split(u' ', Qt::SkipEmptyParts);
        QStringList chordParts = modifiers;
        chordParts.append(binding.key);

        lines.append(QStringLiteral("hl.bind(%1, hl.dsp.exec_cmd(%2))")
            .arg(kdlQuote(chordParts.join(QStringLiteral(" + "))), kdlQuote(shortcutCommand(binding))));
    }
    lines.append(QStringLiteral("-- Dynamic Island shortcuts: end."));
    return lines.join(u'\n');
}

QString niriConfigForBindings(const QVariantList &shortcutBindings)
{
    QStringList lines;
    lines.append(QStringLiteral("// Generated by Dynamic Island. Edit shortcuts in the Dynamic Island config app."));
    lines.append(QStringLiteral("// These binds call Quickshell IPC; the same commands can be reused in scripts."));
    lines.append(QStringLiteral("binds {"));

    for (const QVariant &value : shortcutBindings) {
        const ShortcutBinding binding = bindingFromVariant(value);
        if (binding.key.isEmpty() || niriBindChord(binding).isEmpty())
            continue;
        lines.append(niriSpawnLine(binding));
    }

    lines.append(QStringLiteral("}"));
    lines.append(QString());
    return lines.join(u'\n');
}

QByteArray stripJsonComments(const QByteArray &input)
{
    QByteArray output;
    output.reserve(input.size());

    enum class State {
        Normal,
        String,
        LineComment,
        BlockComment,
    };

    State state = State::Normal;
    bool escaped = false;

    for (qsizetype i = 0; i < input.size(); ++i) {
        const char ch = input.at(i);
        const char next = i + 1 < input.size() ? input.at(i + 1) : '\0';

        switch (state) {
        case State::Normal:
            if (ch == '"') {
                output.append(ch);
                state = State::String;
            } else if (ch == '/' && next == '/') {
                output.append(' ');
                output.append(' ');
                ++i;
                state = State::LineComment;
            } else if (ch == '/' && next == '*') {
                output.append(' ');
                output.append(' ');
                ++i;
                state = State::BlockComment;
            } else {
                output.append(ch);
            }
            break;
        case State::String:
            output.append(ch);
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                state = State::Normal;
            }
            break;
        case State::LineComment:
            if (ch == '\n' || ch == '\r') {
                output.append(ch);
                state = State::Normal;
            } else {
                output.append(' ');
            }
            break;
        case State::BlockComment:
            if (ch == '*' && next == '/') {
                output.append(' ');
                output.append(' ');
                ++i;
                state = State::Normal;
            } else if (ch == '\n' || ch == '\r') {
                output.append(ch);
            } else {
                output.append(' ');
            }
            break;
        }
    }

    return output;
}

} // namespace DynamicIslandConfigUtils
