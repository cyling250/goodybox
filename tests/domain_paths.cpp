// ============================================================
// 域逻辑单元测试：路径单一出口（P1-1）
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/paths/Paths.h"
#include "app/CrashReporter.h" // D3：崩溃转储路径拼接/开关抽纯决策直测

class PathsTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- Paths 单一出口（P1-1）：收口不改值——各出口与历史口径逐一相等；
    //      override 注入只影响 dataRoot 系，calendar/box 不受牵连 ----
    void paths_outlets_match_legacy()
    {
        const QString legacyRoot =
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QCOMPARE(Paths::dataRoot(), legacyRoot);
        QCOMPARE(Paths::monitorDir(), legacyRoot + QStringLiteral("/monitor"));
        QCOMPARE(Paths::capturesDir(), legacyRoot + QStringLiteral("/captures"));
        QCOMPARE(Paths::digestDir(), legacyRoot + QStringLiteral("/dsh"));
        QCOMPARE(Paths::probeDir(), legacyRoot + QStringLiteral("/probe"));

        QString base = qEnvironmentVariable("LOCALAPPDATA");
        if (base.isEmpty())
            base = QDir::homePath();
        QCOMPARE(Paths::calendarDir(),
                 QDir(base + QStringLiteral("/GoodyBox/calendar")).absolutePath());
        QCOMPARE(Paths::boxDir(),
                 QDir::fromNativeSeparators(base) + QStringLiteral("/GoodyBox/box"));

        // 注入口：dataRoot 系跟随；单层 env 口径与 dsh 家不被牵连
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Paths::setDataRootOverride(tmp.path());
        QCOMPARE(Paths::dataRoot(), tmp.path());
        QCOMPARE(Paths::monitorDir(), tmp.path() + QStringLiteral("/monitor"));
        QCOMPARE(Paths::calendarDir(),
                 QDir(base + QStringLiteral("/GoodyBox/calendar")).absolutePath());
        Paths::setDataRootOverride(QString());
        QCOMPARE(Paths::dataRoot(), legacyRoot);
    }

    // ============================================================
    // ---- D3 测试保护网：CrashReporter 抽纯决策（T-051 崩溃自诊）。
    //      只测纯决策，不真触发崩溃、不写真实转储 ----
    // ============================================================

    // 转储路径解析：exe 全路径按最后一个反斜杠取目录 → 旁路 crash/ 目录
    // + GoodyBox-<YYYYMMDD>-<HHMMSS> 时间戳落点（.dmp/.log 同名成对）
    void crashreport_dump_path_composition()
    {
        const CrashDumpPaths p = composeCrashDumpPaths(L"C:\\app\\GoodyBox.exe",
                                                       2026, 12, 14, 8, 9, 10);
        QCOMPARE(QString::fromWCharArray(p.dir), QStringLiteral("C:\\app\\crash"));
        QCOMPARE(QString::fromWCharArray(p.dump),
                 QStringLiteral("C:\\app\\crash\\GoodyBox-20261214-080910.dmp"));
        QCOMPARE(QString::fromWCharArray(p.log),
                 QStringLiteral("C:\\app\\crash\\GoodyBox-20261214-080910.log"));
        // 多级目录同样按最后一个反斜杠切；月/日/时分秒补零到两位
        const CrashDumpPaths deep = composeCrashDumpPaths(L"D:\\bin\\sub\\GoodyBox.exe",
                                                          2026, 3, 5, 7, 8, 9);
        QCOMPARE(QString::fromWCharArray(deep.dir), QStringLiteral("D:\\bin\\sub\\crash"));
        QCOMPARE(QString::fromWCharArray(deep.dump),
                 QStringLiteral("D:\\bin\\sub\\crash\\GoodyBox-20260305-070809.dmp"));
        QCOMPARE(QString::fromWCharArray(deep.log),
                 QStringLiteral("D:\\bin\\sub\\crash\\GoodyBox-20260305-070809.log"));
    }

    // 开关矩阵：落点非空才放行写盘——裸文件名/空串/空指针的 exe 路径拼出
    // 全空落点（= 开关关闭，writeDump 与日志句柄分支共用此判定），合法
    // exe 路径三路齐备
    void crashreport_switch_matrix()
    {
        // 无反斜杠（GetModuleFileName 失败/裸文件名形态）：三路全空
        const CrashDumpPaths bare = composeCrashDumpPaths(L"GoodyBox.exe", 2026, 1, 2, 3, 4, 5);
        QVERIFY(!crashPathArmed(bare.dir));
        QVERIFY(!crashPathArmed(bare.dump));
        QVERIFY(!crashPathArmed(bare.log));
        const CrashDumpPaths empty = composeCrashDumpPaths(L"", 2026, 1, 2, 3, 4, 5);
        QVERIFY(!crashPathArmed(empty.dump));
        QVERIFY(!crashPathArmed(nullptr));
        QVERIFY(crashPathArmed(L"C:\\x.dmp")); // 非空即放行
        // 合法 exe 路径：三路齐备（盘根目录同样成立）
        const CrashDumpPaths ok = composeCrashDumpPaths(L"C:\\GoodyBox.exe", 2026, 1, 2, 3, 4, 5);
        QVERIFY(crashPathArmed(ok.dir));
        QVERIFY(crashPathArmed(ok.dump));
        QVERIFY(crashPathArmed(ok.log));
    }
};

int runPathsTests(int argc, char *argv[])
{
    PathsTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_paths.moc"
