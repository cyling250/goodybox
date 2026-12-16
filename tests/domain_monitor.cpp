// ============================================================
// 域逻辑单元测试：监控——活动存储 / 时间线 / IME / 剪贴板编解码 / UIA / 文本镜像 / OCR 管线
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/monitor/ActivityStore.h"
#include "core/monitor/ClipboardCodec.h"
#include "core/monitor/ClipboardListener.h" // 批1：防抖分发/回包补拍决策纯函数直测
#include "core/monitor/ImeCommitDetector.h"
#include "core/monitor/InputActivityMonitor.h"
#include "core/monitor/OwnWriteGuard.h"
#include "core/monitor/SnapshotOcrPipeline.h"
#include "core/monitor/TextMirrorMonitor.h"
#include "core/monitor/UiaTextReader.h"
#include "core/ocr/RapidOcrService.h"
#include <QProcess> // 引擎状态枚举（shouldRestartEngine 决策矩阵）

class MonitorTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- RapidOcrService：OCR 行序重排（半行高容差同行判定，R3 #8） ----
    void ocr_reading_order_half_row_tolerance()
    {
        // 同一文本行的 y 微差（≤半行高）不拆行：行内按 left 排
        QVector<OcrBox> boxes;
        OcrBox a; a.rect = QRect(200, 100, 50, 20); a.text = QStringLiteral("B");
        OcrBox b; b.rect = QRect(10, 103, 40, 20); b.text = QStringLiteral("A"); // 与 a 同行（top 微差 3px）
        OcrBox c; c.rect = QRect(0, 140, 30, 20); c.text = QStringLiteral("C");  // 下一行
        boxes << a << b << c;
        sortOcrBoxesReadingOrder(boxes);
        QCOMPARE(boxes[0].text, QStringLiteral("A"));
        QCOMPARE(boxes[1].text, QStringLiteral("B"));
        QCOMPARE(boxes[2].text, QStringLiteral("C"));

        // 超出半行高容差（|Δtop| > 行高中点）：按上下行排序
        QVector<OcrBox> twoLines;
        OcrBox low; low.rect = QRect(0, 100 + 20, 30, 20); low.text = QStringLiteral("low");
        OcrBox high; high.rect = QRect(0, 100, 30, 20); high.text = QStringLiteral("high");
        twoLines << low << high;
        sortOcrBoxesReadingOrder(twoLines);
        QCOMPARE(twoLines[0].text, QStringLiteral("high"));
        QCOMPARE(twoLines[1].text, QStringLiteral("low"));
    }
    // ---- ActivityStore：JSONL 落盘 / 保留期清理 ----
    void activity_store_write_and_prune()
    {
        QTemporaryDir base;
        QVERIFY(base.isValid());

        {
            ActivityStore store(base.path());
            store.setRetentionDays(1);
            store.start();
            QJsonObject ev;
            ev.insert("ts", 1000);
            ev.insert("text", QStringLiteral("hello"));
            store.append(QStringLiteral("keys"), ev);
            store.flushBlocking(); // 同步等待 worker 落盘

            const QString dayDir =
                base.path() + QLatin1Char('/') + QDate::currentDate().toString("yyyy-MM-dd");
            QFile keys(dayDir + "/keys.jsonl");
            QVERIFY(keys.open(QIODevice::ReadOnly));
            const QByteArray firstLine = keys.readAll().split('\n').first();
            QCOMPARE(QJsonDocument::fromJson(firstLine).object().value("text").toString(),
                     QStringLiteral("hello"));
            keys.close();

            // 第二个流、第二批写入（句柄复用路径）
            QJsonObject seg;
            seg.insert("start", 0);
            store.append(QStringLiteral("timeline"), seg);
            store.flushBlocking();
            QVERIFY(QFileInfo::exists(dayDir + "/timeline.jsonl"));
        }

        // 保留期：手工造一个 3 天前的日目录，retention=1 的 store 启动即清
        const QString oldDay = base.path() + QLatin1Char('/')
                               + QDate::currentDate().addDays(-3).toString("yyyy-MM-dd");
        QVERIFY(QDir().mkpath(oldDay));
        QFile oldFile(oldDay + "/keys.jsonl");
        QVERIFY(oldFile.open(QIODevice::WriteOnly));
        oldFile.close();
        ActivityStore store2(base.path());
        store2.setRetentionDays(1);
        store2.start(); // prune 排入 worker 队列
        store2.stop();  // quit 事件排在 prune 之后 → wait() 返回时清理已完成
        QVERIFY(!QDir(oldDay).exists());
    }

    // ---- InputActivityMonitor：时间线状态机 ----
    void input_monitor_segments()
    {
        InputActivityMonitor m;
        m.setIdleThresholdSec(120);
        qint64 clock = 1000000;
        m.setClock([&clock] { return clock; });

        QList<TimelineSegment> closed;
        connect(&m, &InputActivityMonitor::segmentClosed,
                [&closed](const TimelineSegment &s) { closed << s; });

        m.setWindowContext(1, QStringLiteral("a.exe"), QStringLiteral("Doc1"));
        m.noteKeydown();
        m.noteClick();
        for (int i = 0; i < 10; ++i) {
            clock += 1000;
            m.tick(); // 10 秒活跃
        }
        QCOMPARE(closed.size(), 0);

        // 空闲超时 → 段闭合，end = 最后输入时刻（发呆不计时长）
        clock += 200 * 1000;
        m.tick();
        QCOMPARE(closed.size(), 1);
        QVERIFY(closed.last().idleEnded);
        QCOMPARE(closed.last().app, QStringLiteral("a.exe"));
        QCOMPARE(closed.last().keystrokes, 1);
        QCOMPARE(closed.last().clicks, 1);
        QCOMPARE(closed.last().activeSec, 10);
        QVERIFY(closed.last().endMs < clock - 100 * 1000);

        // 空闲后同窗输入 → 原位续开新段（无需前台事件）
        m.noteKeydown();
        m.noteKeydown();
        clock += 1000;
        m.tick();
        m.flush();
        QCOMPARE(closed.size(), 2);
        QCOMPARE(closed.last().keystrokes, 2);
        QVERIFY(!closed.last().idleEnded);

        // 切窗 → 旧段闭合；新窗无输入不开段
        clock += 1000;
        m.setWindowContext(2, QStringLiteral("b.exe"), QStringLiteral("Other"));
        m.noteClick();
        clock += 1000;
        m.setWindowContext(3, QStringLiteral("c.exe"), QStringLiteral("Never"));
        m.flush();
        QCOMPARE(closed.size(), 3);
        QCOMPARE(closed.last().app, QStringLiteral("b.exe"));
        QCOMPARE(closed.last().clicks, 1);

        // 同窗长会话 60s 切片：满 60s 自动闭合并原位续开
        m.setWindowContext(4, QStringLiteral("d.exe"), QStringLiteral("Long"));
        m.noteKeydown();
        for (int i = 0; i < 60; ++i) {
            clock += 1000;
            m.tick();
        }
        QCOMPARE(closed.size(), 4); // 第 60s 心跳触发切片
        QCOMPARE(closed.last().activeSec, 60);
        m.flush();
        QCOMPARE(closed.size(), 5); // 切片后的续段
        QCOMPARE(closed.last().activeSec, 0);
    }
    // ---- ImeCommitDetector：CJK 布局 + 字母后确认键 = 疑似上屏 ----
    void ime_commit_detector()
    {
        ImeCommitDetector d;
        qint64 clock = 1000000;
        d.setClock([&clock] { return clock; });
        bool cjkIme = true;
        d.setImeGate([&cjkIme] { return cjkIme; });

        int commits = 0;
        connect(&d, &ImeCommitDetector::commitDetected, [&] { ++commits; });

        const int kVkA = 0x41, kVkSpace = 0x20, kVkReturn = 0x0D, kVkD2 = 0x32;

        // 英文布局：字母 + 空格 → 不触发
        cjkIme = false;
        d.onKeyEvent(kVkA, true);
        d.onKeyEvent(kVkSpace, true);
        QCOMPARE(commits, 0);

        // CJK 布局：拼音字母后按候选确认键 → 触发（数字备选与空格首选各一次）
        cjkIme = true;
        d.onKeyEvent(kVkA, true);
        d.onKeyEvent(kVkD2, true); // 数字 2 = 候选 2 确认
        QCOMPARE(commits, 1);
        d.onKeyEvent(kVkSpace, true); // 同一组合期内的空格首选：再次触发
        QCOMPARE(commits, 2);

        // 超过 3s 的字母记忆失效：老字母 + 空格 → 不触发
        clock += 10000;
        d.onKeyEvent(kVkSpace, true);
        QCOMPARE(commits, 2);

        // 换窗重置
        d.onKeyEvent(kVkA, true);
        d.reset();
        d.onKeyEvent(kVkSpace, true);
        QCOMPARE(commits, 2);

        // CJK 布局下字母 + 回车（上屏原文）→ 触发
        d.onKeyEvent(kVkA, true);
        d.onKeyEvent(kVkReturn, true);
        QCOMPARE(commits, 3);
    }

    // ---- SnapshotOcrPipeline::diffAdded：增量去重 ----
    void ocr_diff_added()
    {
        // 首次：全量记入
        QCOMPARE(SnapshotOcrPipeline::diffAdded(QString(), QStringLiteral("你好世界")),
                 QStringLiteral("你好世界"));
        // 打字增长型：新增在尾部
        QCOMPARE(SnapshotOcrPipeline::diffAdded(QStringLiteral("你好"), QStringLiteral("你好世界")),
                 QStringLiteral("世界"));
        // 屏幕滚动型：新增在头部
        QCOMPARE(SnapshotOcrPipeline::diffAdded(QStringLiteral("世界"), QStringLiteral("你好世界")),
                 QStringLiteral("你好"));
        // 中段插入型（endsWith 分支命中，尾部空格由调用方 trim）
        QCOMPARE(SnapshotOcrPipeline::diffAdded(QStringLiteral("B C"), QStringLiteral("A B C")),
                 QStringLiteral("A "));
        // 版面大改：宁缺毋滥
        QVERIFY(SnapshotOcrPipeline::diffAdded(QStringLiteral("旧版面"), QStringLiteral("完全不同"))
                    .isEmpty());
        // 无变化
        QVERIFY(SnapshotOcrPipeline::diffAdded(QStringLiteral("同"), QStringLiteral("同")).isEmpty());
    }
    // ============================================================
    // Round1 审查修复回归（P0-1/P0-2/P0-3/P1-1/P1-2/P1-6/P1-9）
    // ============================================================

    // ---- ActivityStore 回归：任意流全量落盘（audit 曾因白名单从未落盘）
    //      + stop() 余量落盘（守卫顺序曾丢最后一批缓冲） ----
    void activity_store_audit_stream_and_stop_flush()
    {
        QTemporaryDir base;
        QVERIFY(base.isValid());
        const QString dayDir =
            base.path() + QLatin1Char('/') + QDate::currentDate().toString("yyyy-MM-dd");

        // audit 流（非 monitor 三流的任意流名）必须照常落盘
        {
            ActivityStore store(base.path());
            store.start();
            QJsonObject audit;
            audit.insert("tool", QStringLiteral("shell.run"));
            audit.insert("decision", QStringLiteral("confirm"));
            store.append(QStringLiteral("audit"), audit);
            store.flushBlocking();
            QFile auditFile(dayDir + QStringLiteral("/audit.jsonl"));
            QVERIFY(auditFile.open(QIODevice::ReadOnly));
            const QJsonObject line =
                QJsonDocument::fromJson(auditFile.readAll().split('\n').first()).object();
            QCOMPARE(line.value("tool").toString(), QStringLiteral("shell.run"));
        }

        // 不显式 flush 直接 stop：缓冲余量由 stop() 内部先 flush 再停线程
        ActivityStore store2(base.path());
        store2.start();
        QJsonObject ev;
        ev.insert("ts", 1);
        store2.append(QStringLiteral("keys"), ev);
        store2.append(QStringLiteral("audit"), ev);
        QCOMPARE(store2.bufferedLines(), 2);
        store2.stop();
        QFile keys(dayDir + QStringLiteral("/keys.jsonl"));
        QVERIFY(keys.open(QIODevice::ReadOnly));
        QVERIFY(keys.readAll().size() > 2); // 余量已写（此前 stop 会整批丢弃）
        keys.close();
        QFile auditFile2(dayDir + QStringLiteral("/audit.jsonl"));
        QVERIFY(auditFile2.open(QIODevice::ReadOnly));
        QVERIFY(auditFile2.readAll().contains(QByteArray("\"ts\":1")));
    }

    // ---- SnapshotOcrPipeline::consumeBaselineAdded：基线消费
    //      （尾部 300 截断 / 无新增也推进 / 超 32 窗整体清空） ----
    void ocr_consume_baseline_added_states()
    {
        // 首拍全量新增超 300 字符 → 只留尾部 300（最新输入）
        QHash<quintptr, QString> baseline;
        const QString full = QString(400, QLatin1Char('a'));
        const QString added = SnapshotOcrPipeline::consumeBaselineAdded(baseline, 1, full);
        QCOMPARE(added.size(), 300);
        QCOMPARE(added, QString(300, QLatin1Char('a')));

        // 基线已推进为全文：下次真增量正确返回
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(baseline, 1, full + QStringLiteral("b")),
                 QStringLiteral("b"));

        // 无新增时基线仍推进（不是"无新增就不记"），下次真增量才对
        //（新增文本在助手里已 trim：" world" 交由上层，此处回 "world"）
        QHash<quintptr, QString> b2;
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(b2, 7, QStringLiteral("hello")),
                 QStringLiteral("hello"));
        QVERIFY(SnapshotOcrPipeline::consumeBaselineAdded(b2, 7, QStringLiteral("hello"))
                    .isEmpty());
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(b2, 7, QStringLiteral("hello world")),
                 QStringLiteral("world"));

        // 缓存超 32 窗整体清空：下一拍等价首拍（全量返回），旧窗基线一并失效；
        // 当前窗基线存活——T-062 修复(B-1)：原实现"先插后清"把刚插入的当前窗
        // 基线一并清掉，下一次同窗快照会把已记内容重当增量重复落盘
        QHash<quintptr, QString> b3;
        for (quintptr h = 1; h <= 32; ++h)
            SnapshotOcrPipeline::consumeBaselineAdded(b3, h, QStringLiteral("w%1").arg(h));
        QCOMPARE(b3.size(), 32);
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(b3, 33, QStringLiteral("new")),
                 QStringLiteral("new"));
        QCOMPARE(b3.size(), 1); // 整体清空（防膨胀）后仅当前窗存活，不是逐窗淘汰
        QVERIFY(b3.contains(quintptr(33))); // 修复点：当前窗基线不被连根清掉
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(b3, 1, QStringLiteral("w1-late")),
                 QStringLiteral("w1-late")); // 清空后旧窗再拍 = 首拍全量
    }

    // ---- ActivityStore：满 64 行阈值自动移交 ----
    void activity_store_meta_preserved_and_threshold_flush()
    {
        QTemporaryDir base2;
        QVERIFY(base2.isValid());

        // 缓冲满 64 行 → 立即移交 worker（不调 flushBlocking）
        ActivityStore store3(base2.path());
        store3.start();
        for (int i = 0; i < 63; ++i)
            store3.append(QStringLiteral("keys"), QJsonObject{{"i", i}});
        QCOMPARE(store3.bufferedLines(), 63);
        store3.append(QStringLiteral("keys"), QJsonObject{{"i", 63}}); // 第 64 行触发
        QCOMPARE(store3.bufferedLines(), 0);
        store3.stop();
    }
    // ---- ImeCommitDetector：up 事件与非字母非确认键忽略 ----
    void ime_commit_detector_ignores_up_and_other_keys()
    {
        ImeCommitDetector d;
        qint64 clock = 1000000;
        d.setClock([&clock] { return clock; });
        bool cjkIme = true;
        d.setImeGate([&cjkIme] { return cjkIme; });

        int commits = 0;
        connect(&d, &ImeCommitDetector::commitDetected, [&] { ++commits; });

        // 字母的 up 事件不构成组合期证据：随后的空格不触发
        d.onKeyEvent(0x41, false);
        d.onKeyEvent(0x20, true);
        QCOMPARE(commits, 0);

        // 非字母非确认键（F5 等）被忽略：不触发
        d.onKeyEvent(0x74, true); // F5
        d.onKeyEvent(0x20, true);
        QCOMPARE(commits, 0);

        // 对照：字母 down + 确认键 → 正常触发（守卫没有误伤）
        d.onKeyEvent(0x41, true);
        d.onKeyEvent(0x20, true);
        QCOMPARE(commits, 1);
    }

    // ---- ClipboardCodec::looksLikeSecret / maskSecrets：已知前缀命中 ----
    void secret_mask_hits_known_prefixes()
    {
        // 已知前缀 + ≥8 密钥字符 → 命中并整体替换为 [masked]
        QVERIFY(ClipboardCodec::looksLikeSecret(QStringLiteral("sk-abc12345XYZ")));
        QVERIFY(ClipboardCodec::looksLikeSecret(QStringLiteral("ghp_0123456789abcdefghij")));
        QVERIFY(ClipboardCodec::looksLikeSecret(QStringLiteral("AKIAIOSFODNN7EXAMPLE")));
        QVERIFY(ClipboardCodec::looksLikeSecret(QStringLiteral("xoxb-123456789-abcdefghij")));
        QVERIFY(ClipboardCodec::looksLikeSecret(QStringLiteral("eyJhbGciOiJIUzI1NiJ9"))); // JWT 头
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("key=") + QStringLiteral("sk-abc12345XYZ")),
                 QStringLiteral("key=[masked]"));

        // 前缀后不足 8 个密钥字符 → 不打（提到"sk- 开头的笔记"不误伤）
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("sk-")));
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("sk-ab")));
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("ghp_x")));

        // 泛高熵边界：19 位不打（长度不足）；20 位字母数字混合且去重
        // ≥10 → 打
        const QString nineteen = QStringLiteral("Ab1Cd2Ef3Gh4Ij5Kl6M");
        const QString twenty = QStringLiteral("Ab1Cd2Ef3Gh4Ij5Kl6Mn");
        QCOMPARE(nineteen.size(), 19);
        QCOMPARE(twenty.size(), 20);
        QVERIFY(!ClipboardCodec::looksLikeSecret(nineteen));
        QVERIFY(ClipboardCodec::looksLikeSecret(twenty));

        // Bearer 头：上一 token 为 bearer → 当前 token 打码
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("Bearer 0123456789abcdefgh")),
                 QStringLiteral("Bearer [masked]"));
    }

    // ---- ClipboardCodec：良性文本不误打（宁可漏打不多打） ----
    void secret_mask_ignores_benign_text()
    {
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("12345678901234567890"))); // 20 纯数字：无字母
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("aaaaaaaaaaaaaaaaaaaa"))); // 去重 <10
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("https://example.com/a/b"))); // 冒号/点号出集
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("2026-11-12T10:30:00Z"))); // 时间戳
        QVERIFY(!ClipboardCodec::looksLikeSecret(QStringLiteral("中文文本不打码")));

        // 整句原样（含提到 sk- 的中文上下文）
        const QString sentence = QStringLiteral("今天把 sk- 开头的笔记整理进双周报了");
        QCOMPARE(ClipboardCodec::maskSecrets(sentence), sentence);

        // 内嵌前缀只在 '=' ':' 引号后认：键值形态打码，普通词不误伤
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("key=sk-abc12345XYZ")),
                 QStringLiteral("key=[masked]"));
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("task-12345678")),
                 QStringLiteral("task-12345678")); // "task-" 含 "sk-" 但非边界

        // 短 token / 常规词组不动
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("hello world 12345")),
                 QStringLiteral("hello world 12345"));
    }

    // ---- ClipboardCodec：emoji（代理对）跨 200 字符边界 + 中文混排密钥
    // token（T-047-FIX(P3-8④) 补两断言：以实际行为断言，不改 codec 行为）----
    void secret_mask_emoji_surrogate_and_cjk_token()
    {
        // 😀 = U+1F600，UTF-16 代理对（2 QChar）。构造 199 字符垫片 + emoji
        //（占 [199,201)，横跨第 200/201 字符边界）+ 内嵌前缀密钥——头/尾
        // 200 字符切片都会把代理对切半，切片与 token 化不得崩溃
        const QString emoji = QStringLiteral("\U0001F600");
        const QString text = QString(199, QLatin1Char('a')) + emoji
                             + QStringLiteral(" key=sk-abc12345XYZ");
        QVERIFY(text.mid(199, 1).at(0).isHighSurrogate());
        QVERIFY(text.mid(200, 1).at(0).isLowSurrogate());

        // 头切片（代理对前半悬在尾）：单 token 无密钥特征 → 原样返回不崩
        const QString head = text.left(200);
        QCOMPARE(ClipboardCodec::maskSecrets(head), head);
        // 尾切片（代理对后半悬在头）：emoji 归入首个 token 原样保留，
        // 密钥 token 经内嵌前缀规则打码
        const QString tail = text.right(200);
        const QString maskedTail = ClipboardCodec::maskSecrets(tail);
        QVERIFY(maskedTail.endsWith(QStringLiteral(" key=[masked]")));
        QVERIFY(!maskedTail.contains(QStringLiteral("sk-abc12345XYZ")));
        // 全文（emoji 完整落在前 token）：前段原样 + 密钥打码
        QCOMPARE(ClipboardCodec::maskSecrets(text),
                 QString(199, QLatin1Char('a')) + emoji
                     + QStringLiteral(" key=[masked]"));
        // 切片入库形态的事件行构造不崩且打码生效
        ClipboardCodec::ClipboardPayload p;
        p.kind = ClipboardCodec::ClipboardPayload::Kind::Text;
        p.chars = text.size();
        p.hash = ClipboardCodec::contentHash(text.toUtf8(), text.size());
        p.head = head;
        p.tail = tail;
        const QJsonObject o = ClipboardCodec::buildClipboardEvent(1, p, {}, {});
        QVERIFY(o.value(QStringLiteral("head")).toString()
                    .startsWith(QString(199, QLatin1Char('a'))));
        QVERIFY(!o.value(QStringLiteral("tail")).toString()
                     .contains(QStringLiteral("sk-abc12345XYZ")));

        // 中文混排密钥 token：密钥字符集外的汉字使整体不判密、也不打码
        //（宁可漏打不多打；"sk-" 位于 token 首位不构成内嵌前缀边界）
        const QString mixed = QStringLiteral("sk-abc12345XYZ密");
        QVERIFY(!ClipboardCodec::looksLikeSecret(mixed));
        QCOMPARE(ClipboardCodec::maskSecrets(QStringLiteral("复制 ") + mixed),
                 QStringLiteral("复制 ") + mixed);
    }

    // ---- ClipboardCodec::buildClipboardEvent：text 事件 JSON 形状 ----
    void clipboard_event_build_text_shape()
    {
        ClipboardCodec::ClipboardPayload p;
        p.kind = ClipboardCodec::ClipboardPayload::Kind::Text;
        p.chars = 15;
        p.hash = QStringLiteral("abcd1234ef567890:15");
        p.head = QStringLiteral("密钥 sk-abc12345XYZ 在这里");
        p.tail = QStringLiteral("尾部预览");
        const QJsonObject o = ClipboardCodec::buildClipboardEvent(
            1234, p, QStringLiteral("code.exe"), QStringLiteral("main.cpp"));

        QCOMPARE(o.value(QStringLiteral("kind")).toString(), QStringLiteral("text"));
        QCOMPARE(o.value(QStringLiteral("ts")).toDouble(), 1234.0);
        QCOMPARE(o.value(QStringLiteral("app")).toString(), QStringLiteral("code.exe"));
        QCOMPARE(o.value(QStringLiteral("title")).toString(), QStringLiteral("main.cpp"));
        QCOMPARE(o.value(QStringLiteral("chars")).toDouble(), 15.0);
        QCOMPARE(o.value(QStringLiteral("hash")).toString(), QStringLiteral("abcd1234ef567890:15"));
        // 预览落盘前已打码：密钥本体不出现在 head，占位符出现
        QVERIFY(o.value(QStringLiteral("head")).toString().contains(QStringLiteral("[masked]")));
        QVERIFY(!o.value(QStringLiteral("head")).toString().contains(QStringLiteral("sk-abc")));
        QCOMPARE(o.value(QStringLiteral("tail")).toString(), QStringLiteral("尾部预览"));
    }

    // ---- ClipboardCodec::buildClipboardEvent：files / image 元数据形状 ----
    void clipboard_event_build_files_and_image()
    {
        // HDROP：路径数组 + 截断标志；图片：只记分辨率与估算字节，无内容
        ClipboardCodec::ClipboardPayload f;
        f.kind = ClipboardCodec::ClipboardPayload::Kind::Files;
        f.paths = QStringList{QStringLiteral("E:/a.txt"), QStringLiteral("E:/b.txt")};
        f.pathsTruncated = true;
        f.hash = QStringLiteral("aaaabbbbccccdddd:7");
        const QJsonObject fo = ClipboardCodec::buildClipboardEvent(5, f, {}, {});
        QCOMPARE(fo.value(QStringLiteral("kind")).toString(), QStringLiteral("files"));
        const QJsonArray paths = fo.value(QStringLiteral("paths")).toArray();
        QCOMPARE(paths.size(), 2);
        QCOMPARE(paths.at(0).toString(), QStringLiteral("E:/a.txt"));
        QCOMPARE(fo.value(QStringLiteral("pathsTruncated")).toBool(), true);
        QVERIFY(!fo.contains(QStringLiteral("head")));

        ClipboardCodec::ClipboardPayload im;
        im.kind = ClipboardCodec::ClipboardPayload::Kind::Image;
        im.width = 1920;
        im.height = 1080;
        im.bytes = 2073600;
        im.hash = QStringLiteral("1111222233334444:2073600");
        const QJsonObject io = ClipboardCodec::buildClipboardEvent(6, im, {}, {});
        QCOMPARE(io.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
        QCOMPARE(io.value(QStringLiteral("width")).toInt(), 1920);
        QCOMPARE(io.value(QStringLiteral("height")).toInt(), 1080);
        QCOMPARE(io.value(QStringLiteral("bytes")).toDouble(), 2073600.0);
        QVERIFY(!io.contains(QStringLiteral("head")));  // 不落预览/内容
        QVERIFY(!io.contains(QStringLiteral("paths")));
    }

    // ---- ClipboardCodec::ClipboardDeduper：去重与 repeat 冲账时序 ----
    void clipboard_dedup_repeat_transitions()
    {
        ClipboardCodec::ClipboardDeduper d;
        // 首次复制 A：直接落条目，无 repeat 冲账
        auto o1 = d.observe(QStringLiteral("A"));
        QVERIFY(o1.entry);
        QVERIFY(o1.repeatHash.isEmpty());
        // 连续重复 A：不追加新行（只内存累计）
        QVERIFY(!d.observe(QStringLiteral("A")).entry);
        QVERIFY(!d.observe(QStringLiteral("A")).entry);
        // 内容变化 → 先冲账 repeat{A,3}（总次数含首条），再落 B 条目
        auto o4 = d.observe(QStringLiteral("B"));
        QCOMPARE(o4.repeatHash, QStringLiteral("A"));
        QCOMPARE(o4.repeatCount, 3);
        QVERIFY(o4.entry);
        // 无重复的换内容：只落条目
        auto o5 = d.observe(QStringLiteral("C"));
        QVERIFY(o5.repeatHash.isEmpty());
        QVERIFY(o5.entry);
        // B 复制两次后收尾：flush 冲账 repeat{B,2} 并复位
        QVERIFY(d.observe(QStringLiteral("B")).entry);
        QVERIFY(!d.observe(QStringLiteral("B")).entry);
        const auto o6 = d.flush();
        QCOMPARE(o6.repeatHash, QStringLiteral("B"));
        QCOMPARE(o6.repeatCount, 2);
        QVERIFY(!o6.entry);
        QCOMPARE(d.pendingRepeatCount(), 0);
        QVERIFY(d.flush().repeatHash.isEmpty()); // 复位后再 flush：无效
    }

    // ---- UiaTextReader::normalize：换行归一 + 对象符剔除 + 限长取尾 ----
    void uia_text_normalize_and_limit()
    {
        using UTR = UiaTextReader;
        QCOMPARE(UTR::normalize(QStringLiteral("a\r\nb\rc")), QStringLiteral("a\nb\nc"));
        QCOMPARE(UTR::normalize(QStringLiteral("x") + QChar(0xFFFC) + QStringLiteral("y")),
                 QStringLiteral("xy"));
        QCOMPARE(UTR::normalize(QStringLiteral("hi\n")), QStringLiteral("hi"));
        QVERIFY(UTR::normalize(QString()).isEmpty());

        const QString big = QString(UTR::kMaxChars + 500, QLatin1Char('a'))
                            + QStringLiteral("TAIL");
        const QString n = UTR::normalize(big);
        QCOMPARE(n.size(), UTR::kMaxChars);
        QVERIFY(n.endsWith(QStringLiteral("TAIL"))); // 限长保留最新输入（尾部）
    }

    // ---- SnapshotOcrPipeline::diffUiaAdded + 双基线隔离 ----
    void ocr_uia_sliding_diff_and_dual_baseline()
    {
        // 常规三案先走：前缀增长型照旧
        QCOMPARE(SnapshotOcrPipeline::diffUiaAdded(QStringLiteral("ABCDE"),
                                                   QStringLiteral("ABCDEfg")),
                 QStringLiteral("fg"));
        // 滑动窗口：旧窗口 "ABCDE"、光标推进后新窗口 "CDEFG"/"DEFGH"——
        // 旧文本非前缀/后缀/子串，靠最长后缀=前缀补解
        QCOMPARE(SnapshotOcrPipeline::diffUiaAdded(QStringLiteral("ABCDE"),
                                                   QStringLiteral("CDEFG")),
                 QStringLiteral("FG"));
        QCOMPARE(SnapshotOcrPipeline::diffUiaAdded(QStringLiteral("ABCDE"),
                                                   QStringLiteral("DEFGH")),
                 QStringLiteral("FGH"));
        // 无重叠（版面大改）→ 宁缺毋滥返回空
        QVERIFY(SnapshotOcrPipeline::diffUiaAdded(QStringLiteral("ABCDE"),
                                                  QStringLiteral("XYZUV"))
                    .isEmpty());

        // 双基线隔离：同一 hwnd 在 OCR 基线与 UIA 基线各自独立推进，
        // 互不把对方全量文本当增量
        QHash<quintptr, QString> ocrBase, uiaBase;
        SnapshotOcrPipeline::consumeBaselineAdded(ocrBase, 9, QStringLiteral("ocrfull"));
        const QString uiaAdded = SnapshotOcrPipeline::consumeBaselineAdded(
            uiaBase, 9, QStringLiteral("uiafulltext"),
            &SnapshotOcrPipeline::diffUiaAdded);
        QCOMPARE(uiaAdded, QStringLiteral("uiafulltext")); // UIA 基线首拍全量
        QCOMPARE(uiaBase.value(9), QStringLiteral("uiafulltext"));
        QVERIFY(ocrBase.value(9) != uiaBase.value(9));     // 两基线互不污染
        // UIA 基线二拍：增量正确
        QCOMPARE(SnapshotOcrPipeline::consumeBaselineAdded(
                     uiaBase, 9, QStringLiteral("uiafulltext+more"),
                     &SnapshotOcrPipeline::diffUiaAdded),
                 QStringLiteral("+more"));
    }

    // ---- TextMirrorStore：双向差分 + 字段影子（T-066 文本镜像） ----
    void text_mirror_store_diff_and_shadows()
    {
        using TM = TextMirrorStore;
        // 纯差分：打字增长 / 回退 / 中段替换 / 无变化 / 空基线
        auto c = TM::diffChange(QStringLiteral("hello"), QStringLiteral("hello world"));
        QVERIFY(c.removed.isEmpty());
        QCOMPARE(c.added, QStringLiteral(" world"));
        c = TM::diffChange(QStringLiteral("hello world"), QStringLiteral("hello"));
        QCOMPARE(c.removed, QStringLiteral(" world"));
        QVERIFY(c.added.isEmpty());
        c = TM::diffChange(QStringLiteral("hello world"), QStringLiteral("hello World"));
        QCOMPARE(c.removed, QStringLiteral("w"));
        QCOMPARE(c.added, QStringLiteral("W"));
        c = TM::diffChange(QStringLiteral("同"), QStringLiteral("同"));
        QVERIFY(c.removed.isEmpty() && c.added.isEmpty());
        c = TM::diffChange(QString(), QStringLiteral("你好"));
        QVERIFY(c.removed.isEmpty());
        QCOMPARE(c.added, QStringLiteral("你好"));

        // 字段身份键退化链：RuntimeId → 元素句柄 → 顶层窗口；窗口身份键：
        // 顶层窗口 → 元素进程号 → 空
        UiaTextReader::Result r;
        r.runtimeId = QStringLiteral("42.7");
        r.elHwnd = 0xAB;
        r.topHwnd = 0x10;
        r.elPid = 7;
        QCOMPARE(TextMirrorMonitor::fieldKeyOf(r), QStringLiteral("r:42.7"));
        QCOMPARE(TextMirrorMonitor::windowKeyOf(r), QStringLiteral("w:10"));
        r.runtimeId.clear();
        QCOMPARE(TextMirrorMonitor::fieldKeyOf(r), QStringLiteral("h:ab"));
        r.elHwnd = 0;
        QCOMPARE(TextMirrorMonitor::fieldKeyOf(r), QStringLiteral("t:10"));
        r.topHwnd = 0;
        QCOMPARE(TextMirrorMonitor::windowKeyOf(r), QStringLiteral("p:7"));
        r.elPid = 0;
        QVERIFY(TextMirrorMonitor::windowKeyOf(r).isEmpty());

        // 影子消费（既有身份）：首拍只建影子，二拍起产增删事件（delete
        // 携带被删原文）
        TM s;
        const QString field = QStringLiteral("r:1.2.3");
        QVERIFY(s.applyRead(field, QStringLiteral("w:1"), QStringLiteral("hello")).isEmpty());
        const auto evs = s.applyRead(field, QStringLiteral("w:1"),
                                     QStringLiteral("hello world"));
        QCOMPARE(evs.size(), 1);
        QCOMPARE(evs.front().kind, QStringLiteral("insert"));
        QCOMPARE(evs.front().text, QStringLiteral(" world"));
        QVERIFY(evs.front().removed.isEmpty());
        QCOMPARE(evs.front().field, field);
        const auto evs2 = s.applyRead(field, QStringLiteral("w:1"), QStringLiteral("hello"));
        QCOMPARE(evs2.size(), 1);
        QCOMPARE(evs2.front().kind, QStringLiteral("delete"));
        QCOMPARE(evs2.front().removed, QStringLiteral(" world"));

        // churn 护栏：两侧齐变合计超阈值判为窗口滑动伪变化（宁缺毋滥丢事件、
        // 基线照常推进）；纯增长不受护栏限制（大段粘贴必须抄全）。f2 与 field
        // 同窗口但内容毫无重叠（重叠 0 < 8），续接不采信 → 静默建影子
        const QString big1 = QString(400, QLatin1Char('a'));
        const QString big2 = QString(400, QLatin1Char('b'));
        QVERIFY(s.applyRead(QStringLiteral("f2"), QStringLiteral("w:1"), big1).isEmpty());
        QVERIFY(s.applyRead(QStringLiteral("f2"), QStringLiteral("w:1"), big2).isEmpty()); // 400+400 > 600 丢弃
        QVERIFY(s.applyRead(QStringLiteral("f2"), QStringLiteral("w:1"), big2).isEmpty()); // 稳态无事件
        const auto evs3 = s.applyRead(field, QStringLiteral("w:1"),
                                      QStringLiteral("hello world")
                                          + QString(800, QLatin1Char('p')));
        QCOMPARE(evs3.size(), 1);
        QCOMPARE(evs3.front().kind, QStringLiteral("insert"));

        // 密码字段影子重置（独立窗口免续接干扰）：dropShadow 后再读按首拍
        // 处理，密码框现状不会以增量形式带出
        s.applyRead(QStringLiteral("pwd"), QStringLiteral("w:2"), QStringLiteral("secret-1"));
        s.dropShadow(QStringLiteral("pwd"));
        QVERIFY(s.applyRead(QStringLiteral("pwd"), QStringLiteral("w:2"), QStringLiteral("secret-2")).isEmpty());

        // LRU 上限：影子数恒 ≤ kMaxFieldShadows；k 系列同窗口但重叠 1 < 8
        // 不续接，全部静默
        for (int i = 0; i < 6; ++i)
            QVERIFY(s.applyRead(QStringLiteral("k%1").arg(i), QStringLiteral("w:9"),
                                QStringLiteral("x")).isEmpty());
        QVERIFY(s.shadowCount() <= TM::kMaxFieldShadows);
    }

    // ---- TextMirrorStore：同窗口续接（UI 重建不吞增量，T-066 验收期修复） ----
    void text_mirror_store_continuation()
    {
        using TM = TextMirrorStore;
        TM s;
        const QString old = QStringLiteral("今天讨论第五章的内容安排");
        QVERIFY(s.applyRead(QStringLiteral("a1"), QStringLiteral("w:c"), old).isEmpty()); // 首拍

        // UI 重建：同窗口新身份、内容小步前进 → 续接补记，field=新身份
        const auto evs = s.applyRead(QStringLiteral("a2"), QStringLiteral("w:c"),
                                     old + QStringLiteral("补充"));
        QCOMPARE(evs.size(), 1);
        QCOMPARE(evs.front().kind, QStringLiteral("insert"));
        QCOMPARE(evs.front().text, QStringLiteral("补充"));
        QCOMPARE(evs.front().field, QStringLiteral("a2"));

        // 重建后内容未变：迁基线不产事件
        QVERIFY(s.applyRead(QStringLiteral("a3"), QStringLiteral("w:c"),
                            old + QStringLiteral("补充")).isEmpty());

        // 重建 + 编辑：续接差分产 replace（改字）
        const auto evs2 = s.applyRead(QStringLiteral("a4"), QStringLiteral("w:c"),
                                      QString(old + QStringLiteral("补充"))
                                          .replace(QStringLiteral("五章"),
                                                   QStringLiteral("四章")));
        QCOMPARE(evs2.size(), 1);
        QCOMPARE(evs2.front().kind, QStringLiteral("replace"));
        QCOMPARE(evs2.front().removed, QStringLiteral("五"));
        QCOMPARE(evs2.front().text, QStringLiteral("四"));

        // 跨窗口不续接：陌生窗口静默建影子
        QVERIFY(s.applyRead(QStringLiteral("b1"), QStringLiteral("w:other"),
                            QStringLiteral("完全不同的一段文字内容")).isEmpty());

        // 重叠不足（2 < 8）不续接：短内容静默
        QVERIFY(s.applyRead(QStringLiteral("c1"), QStringLiteral("w:c"),
                            QStringLiteral("补充")).isEmpty());

        // 窗口身份缺失不续接
        QVERIFY(s.applyRead(QStringLiteral("d1"), QString(), old).isEmpty());
    }

    // ---- OwnWriteGuard：自身写入 seq 记录与排除 ----
    void own_write_guard_seq_membership()
    {
        OwnWriteGuard::reset();
        QVERIFY(!OwnWriteGuard::isSelfWrite(0)); // 0 恒为"非自身"（未写剪贴板）
        QVERIFY(!OwnWriteGuard::isSelfWrite(-7));
#ifdef Q_OS_WIN
        // noteSelfWrite 记录当前会话序列号；期间若有并发写入序列号只会
        // 单调前移，故检查 s1..s1+3 窗口必有命中
        const qint64 s1 = static_cast<qint64>(GetClipboardSequenceNumber());
        OwnWriteGuard::noteSelfWrite();
        bool hit = false;
        for (qint64 s = s1; s <= s1 + 3 && !hit; ++s)
            hit = OwnWriteGuard::isSelfWrite(s);
        QVERIFY(hit);
        // reset 后排除生效（记录被清空）
        OwnWriteGuard::reset();
        QVERIFY(!OwnWriteGuard::isSelfWrite(s1));
#endif
    }
    // ---- 批 R3-3（/optimize #3）：响应侧/决策侧抽纯函数直测 ----

    // ---- T1 OCR 单行响应分流（RapidOcrService::parseResponseLine） ----
    void ocr_parse_response_line()
    {
        using OcrLine = goodybox::RapidOcrService::OcrResponseLine;

        // code=100 两框：trim 后空文本框跳过；命中框按已知四角锁定 quadToRect
        //（最小外接矩形）与 conf=score×100 行为
        const OcrLine r100 = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":100,\"data\":["
                           "{\"box\":[[10,20],[50,20],[50,40],[10,40]],"
                           "\"score\":0.9,\"text\":\"  你好  \"},"
                           "{\"box\":[[0,0],[1,0],[1,1],[0,1]],"
                           "\"score\":0.5,\"text\":\"   \"}]}").toUtf8());
        QVERIFY(r100.handled);
        QVERIFY(r100.ok);
        QCOMPARE(r100.boxes.size(), 1);
        QCOMPARE(r100.boxes.at(0).rect, QRect(10, 20, 40, 20));
        QCOMPARE(r100.boxes.at(0).text, QStringLiteral("你好"));
        QCOMPARE(r100.boxes.at(0).conf, 90.0);
        QVERIFY(r100.note.isEmpty());

        // code=100 空数据：成功应答、无框、无文案
        const OcrLine rEmpty = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":100,\"data\":[]}").toUtf8());
        QVERIFY(rEmpty.handled);
        QVERIFY(rEmpty.ok);
        QCOMPARE(rEmpty.boxes.size(), 0);
        QVERIFY(rEmpty.note.isEmpty());

        // 垃圾框跳过：box 点缺 y 分量（quadToRect 全非法 → 空矩形）与 box 缺失
        const OcrLine rJunk = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":100,\"data\":["
                           "{\"box\":[[1],[2]],\"score\":0.9,\"text\":\"垃圾框\"},"
                           "{\"score\":0.9,\"text\":\"无box\"}]}").toUtf8());
        QVERIFY(rJunk.handled);
        QVERIFY(rJunk.ok);
        QCOMPARE(rJunk.boxes.size(), 0);

        // code=101 无文字：构成完整应答，但按现实现口径 ok=false（失败 + 文案）
        //（空 msg 兜底「未识别到文字」，非空 msg 透传）
        const OcrLine r101 = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":101,\"msg\":\"\"}").toUtf8());
        QVERIFY(r101.handled);
        QVERIFY(!r101.ok);
        QCOMPARE(r101.boxes.size(), 0);
        QCOMPARE(r101.note, QStringLiteral("未识别到文字"));
        const OcrLine r101b = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":101,\"msg\":\"区域无文字\"}").toUtf8());
        QCOMPARE(r101b.note, QStringLiteral("区域无文字"));

        // 其他错误码：空 msg 兜底「OCR 识别失败」/ 非空透传
        const OcrLine rBad = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":999}").toUtf8());
        QVERIFY(rBad.handled);
        QVERIFY(!rBad.ok);
        QCOMPARE(rBad.boxes.size(), 0);
        QCOMPARE(rBad.note, QStringLiteral("OCR 识别失败"));
        const OcrLine rBad2 = goodybox::RapidOcrService::parseResponseLine(
            QStringLiteral("{\"code\":500,\"msg\":\"引擎炸了\"}").toUtf8());
        QCOMPARE(rBad2.note, QStringLiteral("引擎炸了"));

        // 非 JSON 行（如启动日志）：忽略
        const OcrLine rNoise = goodybox::RapidOcrService::parseResponseLine(
            QByteArray("RapidOCR loading models..."));
        QVERIFY(!rNoise.handled);
        QVERIFY(rNoise.note.isEmpty());
        // 空行 / 纯空白：忽略
        QVERIFY(!goodybox::RapidOcrService::parseResponseLine(QByteArray()).handled);
        QVERIFY(!goodybox::RapidOcrService::parseResponseLine(QByteArray("  \t")).handled);
    }
    // ---- 批1 测试保护网：四处抽纯决策直测（OCR 空闲回收/剪贴板防抖/下载收尾） ----

    // ---- T1 OCR 空闲回收判定（RapidOcrService::shouldRecycleIdleEngine） ----
    void ocr_idle_recycle_decision()
    {
        using R = goodybox::RapidOcrService;
        // 忙态（请求在途）：到点不回收——CrashExit 处理器靠 m_busy=false
        // 区分误报，busy 门卫必须保住
        QVERIFY(!R::shouldRecycleIdleEngine(true, true));
        // 引擎进程不存在（从未启动/已回收过）：无事可做
        QVERIFY(!R::shouldRecycleIdleEngine(false, false));
        QVERIFY(!R::shouldRecycleIdleEngine(true, false));
        // 空闲且进程存活（3 分钟到点）：kill 子进程省内存
        QVERIFY(R::shouldRecycleIdleEngine(false, true));
    }

    // ---- T1 引擎启动判定（RapidOcrService::shouldRestartEngine）：在途不重启 ----
    void ocr_engine_restart_decision()
    {
        using R = goodybox::RapidOcrService;
        // 已有实例在途：Starting/Running 不重启（Starting → started 后发送
        // 命令；Running → 暖引擎命令由 onTempImageReady 补发）
        QVERIFY(!R::shouldRestartEngine(true, QProcess::Starting));
        QVERIFY(!R::shouldRestartEngine(true, QProcess::Running));
        // 无进程对象（首次请求）：冷启动
        QVERIFY(R::shouldRestartEngine(false, QProcess::NotRunning));
        QVERIFY(R::shouldRestartEngine(false, QProcess::Starting));
        QVERIFY(R::shouldRestartEngine(false, QProcess::Running));
    }

    // ---- T1 崩溃态应重启（NotRunning 复用对象冷启动；空闲回收 kill 同出口） ----
    void ocr_engine_restart_after_crash()
    {
        using R = goodybox::RapidOcrService;
        // 崩溃退出后：进程对象仍在但状态 NotRunning——下次请求经此分支
        // 自动重启
        QVERIFY(R::shouldRestartEngine(true, QProcess::NotRunning));
        // 空闲回收 kill 后走同一出口：回收与崩溃共用「NotRunning → 重启」
        QVERIFY(R::shouldRecycleIdleEngine(false, true)); // 到点 kill
        QVERIFY(R::shouldRestartEngine(true, QProcess::NotRunning)); // 之后请求重启
    }

    // ---- T2 防抖到点分发决策（ClipboardListener::planDebounceDispatch） ----
    void clip_debounce_dispatch_decision()
    {
        using CD = goodybox::ClipboardListener;
        // busy 门卫：提取在途时到点不取 seq（防堆积，提取完成后回包侧补拍）
        const auto busy = CD::planDebounceDispatch(true, 42);
        QVERIFY(!busy.dispatch);
        // 无挂起更新（上一次提取已覆盖本次）：无事可做
        const auto none = CD::planDebounceDispatch(false, 0);
        QVERIFY(!none.dispatch);
        // 到点取走最近一次更新的 seq
        const auto take = CD::planDebounceDispatch(false, 42);
        QVERIFY(take.dispatch);
        QCOMPARE(take.seq, qint64(42));
    }

    // ---- T2 提取回包丢弃决策（planExtractionCompletion：监控已停整条丢弃） ----
    void clip_extraction_completion_drop()
    {
        using CD = goodybox::ClipboardListener;
        // T-047-FIX(P3-2) 口径：监控已关 → 在途载荷整条丢弃，不落任何一行，
        // 也不补拍（不管挂起 seq 是否残留）
        const auto stopped = CD::planExtractionCompletion(true, 7);
        QVERIFY(stopped.drop);
        QVERIFY(!stopped.followUp);
        const auto stoppedNone = CD::planExtractionCompletion(true, 0);
        QVERIFY(stoppedNone.drop);
        QVERIFY(!stoppedNone.followUp);
    }

    // ---- T2 busy 门卫期间新 seq 排队（回包侧补一拍 50ms 防抖判定） ----
    void clip_extraction_completion_followup()
    {
        using CD = goodybox::ClipboardListener;
        // 提取完成、期间无新更新：处理载荷，不补拍
        const auto quiet = CD::planExtractionCompletion(false, 0);
        QVERIFY(!quiet.drop);
        QVERIFY(!quiet.followUp);
        // busy 门卫期间新 seq 排队口径：noteUpdate 只覆写 pendingSeq 留最新值，
        // 回包侧发现挂起 seq 时补一拍
        const auto queued = CD::planExtractionCompletion(false, 9);
        QVERIFY(!queued.drop);
        QVERIFY(queued.followUp);
    }
};

int runMonitorTests(int argc, char *argv[])
{
    MonitorTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_monitor.moc"
