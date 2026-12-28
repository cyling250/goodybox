// ============================================================
// 域逻辑单元测试：截图历史保留期与 label.json / 二维码识别 / 保存命名
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/capture/QrScanner.h"
#include "core/capture/SmartRectDetector.h" // D3：矩形校验/代次契约/换算抽纯逻辑直测
#include "app/CaptureHistoryJob.h"
#include "ui/capture/OutputController.h" // 保存默认文件名纯逻辑用例

class CaptureHistoryTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- CaptureHistoryJob 保留期判定（抽取的纯函数 captureFileExpired；
    //      pruneExpired 实际按文件 lastModified 判过期，月份目录仅作分组） ----
    void capture_expiry_boundary_exact_30d()
    {
        // 恰满 30 天（== 截点）不算过期：判定为严格小于
        const QDateTime now(QDate(2026, 11, 28), QTime(12, 0, 0));
        QVERIFY(!captureFileExpired(now.addDays(-30), 30, now));
        // 只超 1 秒即过期
        QVERIFY(captureFileExpired(now.addDays(-30).addSecs(-1), 30, now));
    }

    void capture_expiry_one_day_past()
    {
        // 过期 1 天 / 更久 → 过期
        const QDateTime now(QDate(2026, 11, 28), QTime(9, 30, 0));
        QVERIFY(captureFileExpired(now.addDays(-31), 30, now));
        QVERIFY(captureFileExpired(now.addDays(-300), 30, now));
    }

    void capture_expiry_today_and_recent()
    {
        // 今天与 30 天内（29 天前）不过期
        const QDateTime now(QDate(2026, 11, 28), QTime(23, 59, 0));
        QVERIFY(!captureFileExpired(now, 30, now));
        QVERIFY(!captureFileExpired(now.addSecs(-1), 30, now));
        QVERIFY(!captureFileExpired(now.addDays(-29), 30, now));
    }

    void capture_expiry_cross_year_boundary()
    {
        // 跨年日期运算：年初的 30 天截点落在上一年（addDays 日期语义）
        const QDateTime newYear(QDate(2026, 1, 2), QTime(8, 0, 0));
        QCOMPARE(newYear.addDays(-30).date(), QDate(2025, 12, 3));
        QVERIFY(!captureFileExpired(newYear.addDays(-30), 30, newYear));
        QVERIFY(captureFileExpired(newYear.addDays(-31), 30, newYear));
    }

    // ---- CaptureHistoryJob 批 4 线程化抽取的纯函数：label.json 组装 / 挑图 / 清理 ----
    void capture_label_json_fields()
    {
        const QDateTime at(QDate(2026, 11, 28), QTime(10, 20, 30));
        const QJsonObject label = buildCaptureLabelObject(
            QStringLiteral("F:/captures/2025-11/Shot_1.png"),
            QStringLiteral("第一行\n第二行"), at);
        // 键集合锁定：file / labeled_at / ocr 三键，不增不减不改名
        QCOMPARE(label.size(), 3);
        QCOMPARE(label.value(QStringLiteral("file")).toString(),
                 QStringLiteral("F:/captures/2025-11/Shot_1.png"));
        // labeled_at 为 ISODate 时间戳（可回读原时刻）
        QVERIFY(QDateTime::fromString(label.value(QStringLiteral("labeled_at")).toString(),
                                      Qt::ISODate) == at);
        QCOMPARE(label.value(QStringLiteral("ocr")).toString(),
                 QStringLiteral("第一行\n第二行"));
        // Compact 序列化与原实现字节一致（键按字母序 file→labeled_at→ocr，'\n' 原样）
        QCOMPARE(QJsonDocument(label).toJson(QJsonDocument::Compact),
                 QStringLiteral("{\"file\":\"F:/captures/2025-11/Shot_1.png\","
                                "\"labeled_at\":\"2026-11-28T10:20:30\",\"ocr\":"
                                "\"第一行\\n第二行\"}").toUtf8());
    }

    void capture_next_unlabeled_picks_oldest()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString base = root.filePath(QStringLiteral("captures"));
        QVERIFY(QDir().mkpath(base + QStringLiteral("/2025-09")));
        QVERIFY(QDir().mkpath(base + QStringLiteral("/2025-10")));
        QVERIFY(QDir().mkpath(base + QStringLiteral("/2025-11")));
        const QString a = base + QStringLiteral("/2025-09/Shot_a.png");
        const QString b = base + QStringLiteral("/2025-10/Shot_b.png");
        const QString c = base + QStringLiteral("/2025-11/Shot_c.png");
        const QString d = base + QStringLiteral("/2025-11/Shot_d.png");
        for (const QString &p : {a, b, c, d}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        // 全部未标注：最旧月份、月内文件名最小者先（与清理衔接的"最旧优先"节奏）
        QCOMPARE(nextUnlabeledPng(root.path()), a);
        // 已标注（侧车存在）即跳过：a 删除、b 挂侧车 → 挑同月更后的 c（d 留待下轮）
        QVERIFY(QFile::remove(a));
        {
            QFile sidecar(b + QStringLiteral(".label.json"));
            QVERIFY(sidecar.open(QIODevice::WriteOnly));
        }
        QCOMPARE(nextUnlabeledPng(root.path()), c);
        // captures 目录缺失 → 空串
        QCOMPARE(nextUnlabeledPng(root.filePath(QStringLiteral("nonexistent"))), QString());
    }

    void capture_prune_deletes_expired_with_sidecar()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString base = root.filePath(QStringLiteral("captures"));
        QVERIFY(QDir().mkpath(base + QStringLiteral("/2025-09")));
        QVERIFY(QDir().mkpath(base + QStringLiteral("/2025-11")));
        const QString oldPng = base + QStringLiteral("/2025-09/Shot_old.png");
        const QString oldSidecar = oldPng + QStringLiteral(".label.json");
        const QString newPng = base + QStringLiteral("/2025-11/Shot_new.png");
        for (const QString &p : {oldPng, oldSidecar, newPng}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x", 1);
        }
        const QDateTime now(QDate(2026, 11, 28), QTime(12, 0, 0));
        // 老文件 mtime 设为 40 天前（过期）；newPng 当场创建、mtime 即创建时刻（未过期）；
        // 恰等/边界语义由 capture_expiry_* 谓词用例锁定
        {
            QFile f(oldPng);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.setFileTime(now.addDays(-40), QFileDevice::FileModificationTime));
        }
        // 清理执行（worker 中传当前时刻，此处传固定 now 保证确定性）
        pruneExpiredCaptures(root.path(), now);
        // 过期 PNG 与侧车随删；未过期保留
        QVERIFY(!QFileInfo::exists(oldPng));
        QVERIFY(!QFileInfo::exists(oldSidecar));
        QVERIFY(QFileInfo::exists(newPng));
        // 清空后的月份目录回收；仍持有未过期文件的月份目录保留
        QVERIFY(!QFileInfo::exists(base + QStringLiteral("/2025-09")));
        QVERIFY(QFileInfo::exists(base + QStringLiteral("/2025-11")));
    }

    // ---- 二维码识别（zxing-cpp 后端；夹具图内含一个已知内容的二维码） ----
    void qr_scan_fixture()
    {
        if (!qr::available())
            QSKIP("zxing-cpp 未安装（tools/zxing 缺失），跳过");
        QImage img(QCoreApplication::applicationDirPath()
                   + QStringLiteral("/fixtures/qr_test.png"));
        QVERIFY(!img.isNull());
        const QStringList codes = qr::scan(img);
        QCOMPARE(codes.size(), 1);
        QCOMPARE(codes.first(), QStringLiteral("https://goodybox.example/qr-test"));
        // 无码图返回空
        QImage blank(64, 64, QImage::Format_ARGB32);
        blank.fill(Qt::white);
        QVERIFY(qr::scan(blank).isEmpty());
    }
    void output_default_png_name()
    {
        // OutputController 保存默认名（纯逻辑抽出）：固定前缀 + 秒级时间戳 + .png
        const QDateTime t(QDate(2026, 11, 28), QTime(15, 30, 5));
        QCOMPARE(goodybox::defaultScreenshotPngName(t),
                 QStringLiteral("GoodyBox_20261128_153005.png"));
        // 真·跨午夜/年末进位：2026-12-31 23:59:59 加 1 秒推导出 2027-01-01 00:00:00
        const QDateTime rollover = QDateTime(QDate(2026, 12, 31), QTime(23, 59, 59)).addSecs(1);
        QCOMPARE(rollover, QDateTime(QDate(2027, 1, 1), QTime(0, 0, 0))); // 进位后恰为新年元日零点
        QCOMPARE(goodybox::defaultScreenshotPngName(rollover),
                 QStringLiteral("GoodyBox_20270101_000000.png"));
        // 默认参数走当前时间：只锚定形态（前缀/后缀/长度 9+15+4），不锚定具体时刻
        const QString now = goodybox::defaultScreenshotPngName();
        QVERIFY(now.startsWith(QStringLiteral("GoodyBox_")));
        QVERIFY(now.endsWith(QStringLiteral(".png")));
        QCOMPARE(now.length(), 28);
    }

    // ============================================================
    // ---- D3 测试保护网：SmartRectDetector 抽纯逻辑（智能框选；只测抽出
    //      的判定/换算函数，不起 worker 线程、不碰真实窗口枚举） ----
    // ============================================================

    // 退化矩形拒绝：宽高均为正才算有效——不能用面积判断（invalidRect
    // {0,0,-1,-1} 的"负×负"面积为正，恰是本判定要拦的陷阱）
    void smartrect_rect_validation_matrix()
    {
        QVERIFY(smartRectValid(10, 20, 110, 220));  // 常规矩形
        QVERIFY(!smartRectValid(10, 20, 10, 220));  // 零宽（退化线）
        QVERIFY(!smartRectValid(10, 20, 110, 20));  // 零高
        QVERIFY(!smartRectValid(110, 220, 10, 20)); // 负宽高（翻转）
        QVERIFY(!smartRectValid(0, 0, -1, -1));     // invalidRect：面积为正但无效
    }

    // 越界/包含判定：左、上边界闭，右、下边界开（点恰在边界不算包含，
    // 相邻矩形不互吞）
    void smartrect_contains_matrix()
    {
        QVERIFY(smartRectContains(0, 0, 100, 50, 0, 0));   // 左/上边界闭
        QVERIFY(smartRectContains(0, 0, 100, 50, 99, 49)); // 内点
        QVERIFY(!smartRectContains(0, 0, 100, 50, 100, 25)); // 右边界开
        QVERIFY(!smartRectContains(0, 0, 100, 50, 50, 50));  // 下边界开
        QVERIFY(!smartRectContains(0, 0, 100, 50, -1, 25));  // 左侧越界
        QVERIFY(!smartRectContains(0, 0, 100, 50, 50, -1));  // 上侧越界
    }

    // latest-wins 代次契约：检测结果代次与当前捕获代次不等即过期丢弃
    //（同代次有效；旧代次是过期残留；新代次说明截图已重启，同样不收）
    void smartrect_generation_staleness()
    {
        QVERIFY(!smartRectResultStale(7, 7));
        QVERIFY(smartRectResultStale(6, 7));
        QVERIFY(smartRectResultStale(8, 7));
        QVERIFY(smartRectResultStale(0, 1));
    }

    // 检测结果换算：先裁剪到顶层窗口可见范围（虚拟布局矩形可伸出屏幕外），
    // 再按 物理 = 逻辑 × dpr 换回逻辑矩形；dpr<=0 兜底 1.0，qRound 四舍五入
    void smartrect_logical_conversion_and_clamp()
    {
        // dpr=2：物理 (100,50,300,250) → 逻辑 (50,25,100,100)
        QCOMPARE(smartRectLogicalFromPhysical(100, 50, 300, 250, 0, 0, 2000, 1200, 2.0),
                 QRect(50, 25, 100, 100));
        // 伸出 frame 的部分先裁掉再换算
        QCOMPARE(smartRectLogicalFromPhysical(-40, 0, 300, 2600, 0, 0, 2000, 1200, 2.0),
                 QRect(0, 0, 150, 600));
        // dpr<=0 兜底 1.0（异常屏参不产生缩放爆炸）
        QCOMPARE(smartRectLogicalFromPhysical(10, 20, 110, 70, 0, 0, 500, 500, 0.0),
                 QRect(10, 20, 100, 50));
        QCOMPARE(smartRectLogicalFromPhysical(10, 20, 110, 70, 0, 0, 500, 500, -1.5),
                 QRect(10, 20, 100, 50));
        // dpr=1.25 舍入口径：物理 (0,0,10,10) → 逻辑 (0,0,8,8)
        QCOMPARE(smartRectLogicalFromPhysical(0, 0, 10, 10, 0, 0, 100, 100, 1.25),
                 QRect(0, 0, 8, 8));
    }
};

int runCaptureHistoryTests(int argc, char *argv[])
{
    CaptureHistoryTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_capture_history.moc"
