#include <QColor>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "FileShelfModel.h"
#include "StyleTokensBackend.h"
#include "UserConfigBackend.h"

namespace {

class ScopedEnvVar {
public:
    ScopedEnvVar(const char *name, const QByteArray &value)
        : m_name(name)
        , m_hadOld(qEnvironmentVariableIsSet(name))
        , m_oldValue(qgetenv(name)) {
        qputenv(m_name, value);
    }

    ~ScopedEnvVar() {
        if (m_hadOld) {
            qputenv(m_name, m_oldValue);
        } else {
            qunsetenv(m_name);
        }
    }

private:
    const char *m_name;
    bool m_hadOld;
    QByteArray m_oldValue;
};

void writeFile(const QString &path, const QByteArray &content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(content), content.size());
    f.close();
}

}  // namespace

class BackendTests : public QObject {
    Q_OBJECT

private slots:
    void userConfigDefaultsAndReload() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        ScopedEnvVar xdgEnv("XDG_CONFIG_HOME", temp.path().toUtf8());

        UserConfigBackend cfg;
        QCOMPARE(cfg.userConfigPath(), temp.filePath(QStringLiteral("dynamic-island/userconfig.json")));
        QVERIFY(cfg.configError().isEmpty());
        QCOMPARE(cfg.clockFormat(), QStringLiteral("12"));
        QCOMPARE(cfg.islandWidth(), 140);
        QCOMPARE(cfg.islandBackgroundOpacity(), 60);
        QCOMPARE(cfg.dynamicIslandLeftSwipeItems(),
                 QVariantList({QStringLiteral("cpu"),
                               QStringLiteral("ram"),
                               QStringLiteral("disk"),
                               QStringLiteral("temp"),
                               QStringLiteral("power")}));

        writeFile(cfg.userConfigPath(),
                  R"({
                      // Comment should be stripped cleanly
                      "clockFormat": "24",
                      "islandWidth": 175,
                      "islandBackgroundOpacity": 150
                  })");
        cfg.reload();

        QVERIFY(cfg.configError().isEmpty());
        QCOMPARE(cfg.clockFormat(), QStringLiteral("24"));
        QCOMPARE(cfg.islandWidth(), 175);
        QVERIFY(cfg.islandBackgroundOpacity() >= 0 && cfg.islandBackgroundOpacity() <= 100);
    }

    void userConfigMigratesLegacyTideConfigOnlyWhenTargetMissing() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        ScopedEnvVar xdgEnv("XDG_CONFIG_HOME", temp.path().toUtf8());

        const QString legacyPath = temp.filePath(QStringLiteral("tide-island/userconfig.json"));
        const QString newPath = temp.filePath(QStringLiteral("dynamic-island/userconfig.json"));
        writeFile(legacyPath, R"({"clockFormat": "24", "islandWidth": 182})");

        {
            UserConfigBackend cfg;
            QVERIFY(QFileInfo::exists(newPath));
            QCOMPARE(cfg.clockFormat(), QStringLiteral("24"));
            QCOMPARE(cfg.islandWidth(), 182);
        }

        // Existing new config must not be overwritten if legacy differs.
        writeFile(legacyPath, R"({"clockFormat": "12", "islandWidth": 999})");
        UserConfigBackend secondCfg;
        QCOMPARE(secondCfg.clockFormat(), QStringLiteral("24"));
        QCOMPARE(secondCfg.islandWidth(), 182);
    }

    void userConfigReportsInvalidJsonError() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        ScopedEnvVar xdgEnv("XDG_CONFIG_HOME", temp.path().toUtf8());

        writeFile(temp.filePath(QStringLiteral("dynamic-island/userconfig.json")), "{ invalid json");
        UserConfigBackend cfg;
        QVERIFY(!cfg.configError().isEmpty());
    }

    void fileShelfOperations() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());

        const QString fileA = temp.filePath(QStringLiteral("alpha.txt"));
        const QString fileB = temp.filePath(QStringLiteral("beta_document.md"));
        const QString dirC = temp.filePath(QStringLiteral("folder"));
        writeFile(fileA, "hello");
        writeFile(fileB, "world");
        QVERIFY(QDir().mkpath(dirC));

        FileShelfModel shelf;
        QSignalSpy countSpy(&shelf, &FileShelfModel::countChanged);

        const QUrl urlA = QUrl::fromLocalFile(fileA);
        const QUrl urlB = QUrl::fromLocalFile(fileB);
        const QUrl urlDir = QUrl::fromLocalFile(dirC);

        QCOMPARE(shelf.addUrls(QVariantList{urlA, urlB}), 2);
        QCOMPARE(shelf.count(), 2);
        QCOMPARE(shelf.rowCount(), 2);
        QCOMPARE(countSpy.count(), 2);

        // Duplicate URLs must not be added again.
        QCOMPARE(shelf.addUrls(QVariantList{urlA}), 0);
        QCOMPARE(shelf.count(), 2);

        // URI list adds directory while skipping comments/duplicates.
        const QString uriList = QStringLiteral("# comment\r\n%1\r\n%2\r\n")
                                    .arg(urlA.toString(), urlDir.toString());
        QCOMPARE(shelf.addUriList(uriList), 1);
        QCOMPARE(shelf.count(), 3);

        const QVariantMap first = shelf.get(0);
        QCOMPARE(first.value(QStringLiteral("fileName")).toString(), QStringLiteral("alpha.txt"));
        QCOMPARE(first.value(QStringLiteral("exists")).toBool(), true);
        QCOMPARE(first.value(QStringLiteral("directory")).toBool(), false);

        const QVariantMap dirItem = shelf.get(2);
        QCOMPARE(dirItem.value(QStringLiteral("fileName")).toString(), QStringLiteral("folder"));
        QCOMPARE(dirItem.value(QStringLiteral("directory")).toBool(), true);

        QVERIFY(shelf.move(2, 0));
        QCOMPARE(shelf.get(0).value(QStringLiteral("fileName")).toString(), QStringLiteral("folder"));
        QVERIFY(shelf.removeAt(1));
        QCOMPARE(shelf.count(), 2);

        shelf.refresh();
        QCOMPARE(shelf.count(), 2);

        shelf.clear();
        QCOMPARE(shelf.count(), 0);
    }

    void styleTokensValues() {
        StyleTokensBackend tokens;
        QCOMPARE(tokens.transparent().alpha(), 0);
        QCOMPARE(tokens.white(), QColor(Qt::white));
        QVERIFY(tokens.panel().isValid());
        QVERIFY(tokens.workspaceOverlay().isValid());
        QVERIFY(tokens.workspaceActiveBorder().isValid());
        QCOMPARE(tokens.radiusPanel(), 28);
        QCOMPARE(tokens.durationStandard(), 280);
    }
};

QTEST_GUILESS_MAIN(BackendTests)
#include "backend_tests.moc"
