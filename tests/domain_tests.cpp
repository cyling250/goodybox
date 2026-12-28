#pragma once

#ifdef _WIN32 // Q_OS_WIN 要等 Qt 头才定义，此处用编译器内置宏
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h> // OwnWriteGuard 用例读 GetClipboardSequenceNumber（先于 Qt）
#endif

#include <QtTest/QtTest>

#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <vector>
#include <QSet>
#include "core/agentharness/AgentHarness.h"
#include "core/annotation/AnnotationCanvas.h"
#include "core/calendar/CalendarLayout.h"
#include "core/box/BoxLayout.h"
#include "core/box/BoxCatalog.h"
#include "mcpserver/McpTools.h"
#include "mcpserver/McpModules.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoProposal.h"
#include "core/calendar/TodoScheduler.h"
#include "core/annotation/AnnotationItem.h"
#include "core/annotation/AnnotationPainter.h"
#include "core/capture/QrScanner.h"
#include "core/hotkey/HotKeyNames.h"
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
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "core/sync/SyncEngine.h" // T-130 待办云同步域逻辑（SyncTypes/SyncState 随之）
#include "core/update/UpdateChecker.h"
#include "core/update/DshDesktopSetupService.h"
#include "core/update/UpdateDownloader.h" // 批1：下载收尾判定纯函数直测
#include "app/CaptureHistoryJob.h"
#include "app/modules/AgentInboxModule.h" // 批4：收件表超限淘汰序纯函数直测
#include "app/modules/GahModule.h"        // 批4：DSH 清场一次性判定纯函数直测
#include "core/translation/Languages.h"
#include "core/translation/Translator.h"
#include "core/translation/SelectionTranslator.h" // 批 R3-3：decidePoll 纯函数直测
#include "core/box/IconService.h"                 // 批 R3-3：normalizeIconAlpha 纯函数直测
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"
#include "ui/capture/OutputController.h" // 保存默认文件名纯逻辑用例
#include "core/search/FileIndex.h"       // T-093 全盘秒搜域逻辑
#include "core/search/SearchQuery.h"
#include "core/search/SearchEngine.h"    // 批 2：reconcileVolumes 纯函数直测
#include "core/search/SnapshotSearcher.h"
#include "core/search/UsnJournal.h"      // 批 1：usn_detail 解析纯函数直测

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply> // 批1：UpdateDownloader 错误码枚举用例
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace goodybox;

// ============================================================
// 域逻辑单元测试（无 GUI）：标注画板/OCR 行序、语言映射、翻译辅助与
// <think> 清洗、更新版本比较、截图历史保留期、日历农历、收纳盒布局、
// 监控与剪贴板编解码、MCP 工具入参校验等域逻辑
// ============================================================
class DomainTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- AnnotationCanvas ----
    void canvas_add_undo_redo()
    {
        AnnotationCanvas c;
        QVERIFY(!c.canUndo());
        QVERIFY(!c.canRedo());

        c.addItem(AnnotationItem{}); // 入撤销栈
        QCOMPARE(c.items.size(), 1);
        QVERIFY(c.canUndo());
        QVERIFY(!c.canRedo()); // 新操作清空重做栈

        c.undo();
        QCOMPARE(c.items.size(), 0);
        QVERIFY(c.canRedo());

        c.redo();
        QCOMPARE(c.items.size(), 1);

        c.undo();
        c.undo(); // 多余撤销应安全无操作
        QCOMPARE(c.items.size(), 0);
    }

    void canvas_interactive_edit()
    {
        AnnotationCanvas c;
        c.addItem(AnnotationItem{});
        QCOMPARE(c.items.size(), 1);

        // 交互式修改：pushSnapshot 后原位替换，一次撤销即回修改前
        c.pushSnapshot();
        AnnotationItem moved{};
        moved.rect = QRectF(10, 10, 30, 30);
        c.setItem(0, moved);
        QCOMPARE(c.items.size(), 1);
        QCOMPARE(c.items[0].rect, QRectF(10, 10, 30, 30));
        c.undo();
        QCOMPARE(c.items.size(), 1);
        QVERIFY(c.items[0].rect.isNull());

        // setItem / removeItem 的越界安全
        c.setItem(5, moved);
        c.removeItem(-1);
        c.removeItem(5);
        QCOMPARE(c.items.size(), 1);
    }

    void canvas_clear_resets_undo()
    {
        AnnotationCanvas c;
        c.addItem(AnnotationItem{});
        c.addItem(AnnotationItem{});
        QVERIFY(c.canUndo());

        c.clear(); // 重新截图：标注与撤销/重做栈一并清空
        QCOMPARE(c.items.size(), 0);
        QVERIFY(!c.canUndo());
        QVERIFY(!c.canRedo());
    }

    void canvas_undo_stack_capped()
    {
        // 撤销栈上限 20 步 FIFO 淘汰（R3 #6）：长会话全量快照不再无界增长
        AnnotationCanvas c;
        AnnotationItem it{};
        it.rect = QRectF(0, 0, 10, 10);
        for (int i = 0; i < 25; ++i)
            c.addItem(it); // 每次入撤销栈

        for (int i = 0; i < 20; ++i) {
            QVERIFY(c.canUndo());
            c.undo();
        }
        QVERIFY(!c.canUndo()); // 最早的 5 个快照已被淘汰（空态不再可回退）
        QCOMPARE(c.items.size(), 5);

        // 重做链完整：上限内淘汰的只是撤销历史，重做仍能回到最新
        for (int i = 0; i < 20; ++i) {
            QVERIFY(c.canRedo());
            c.redo();
        }
        QVERIFY(!c.canRedo());
        QCOMPARE(c.items.size(), 25);
    }

    // ---- AnnotationPainter：马赛克缩放预览帧跳过重采样（R3 #24） ----
    void mosaic_scaled_preview_skips_resample()
    {
        AnnotationItem it{};
        it.type = AnnotationType::Mosaic;
        it.rect = QRectF(0, 0, 100, 100);
        it.mosaicImage = QImage(200, 200, QImage::Format_ARGB32);
        it.mosaicImage.fill(Qt::red);

        // 预览帧（拖拽中间帧）：mosaicImage 保持起始图原样（COW 零拷贝，
        // 绘制端按目标矩形拉伸），不做整幅 SmoothTransformation
        const AnnotationItem preview =
            AnnotationPainter::scaledItem(it, QRectF(0, 0, 50, 50), false, false, true);
        QCOMPARE(preview.mosaicImage.size(), QSize(200, 200));

        // 定稿帧（松手）：随框等比缩放到新边界
        const AnnotationItem finalItem =
            AnnotationPainter::scaledItem(it, QRectF(0, 0, 50, 50), false, false, false);
        QCOMPARE(finalItem.mosaicImage.size(), QSize(100, 100));
    }

    // ---- AnnotationPainter：富文本项可重复绘制（布局缓存路径，R3 #25） ----
    void rich_text_draw_repeated_no_crash()
    {
        AnnotationItem it{};
        it.type = AnnotationType::Text;
        it.html = QStringLiteral("<span style=\"font-size:20px\">Hello <b>World</b></span>");
        it.font = QFont(QStringLiteral("Arial"), 12);
        it.color = Qt::black;
        it.rect = QRectF(0, 0, 200, 40);
        QImage img(200, 40, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        AnnotationPainter::drawOne(p, it); // 首次：建文档入缓存
        AnnotationPainter::drawOne(p, it); // 再次：命中缓存，输出一致
        p.end();
    }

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

    // ---- Languages ----
    void languages_round_trip()
    {
        const QStringList displays = languageDisplays();
        QVERIFY(displays.size() >= 9);
        for (const QString &display : displays)
            QCOMPARE(langCodeToDisplay(displayToLangCode(display)), display);
    }

    void languages_unknown_passthrough()
    {
        // 无法识别的显示名原样返回（兼容自定义语言代码）
        QCOMPARE(displayToLangCode(QStringLiteral(" pt ")), QStringLiteral("pt"));
        QCOMPARE(langCodeToDisplay(QStringLiteral("pt")), QStringLiteral("pt"));
    }

    // ---- HotKeyNames ----
    void hotkey_display_names()
    {
        QCOMPARE(hotKeyDisplayName(0x70), QStringLiteral("F1"));
        QCOMPARE(hotKeyDisplayName(0x87), QStringLiteral("F24"));
        QCOMPARE(hotKeyDisplayName(0x58), QStringLiteral("X"));
        QCOMPARE(hotKeyDisplayName(0x31), QStringLiteral("1"));
        // 修饰键顺序固定 Ctrl+Alt+Shift+Win（与划词热键文案一致）
        QCOMPARE(hotKeyDisplayName(0x58, 0x2 | 0x1 | 0x4),
                 QStringLiteral("Ctrl+Alt+Shift+X"));
        QCOMPARE(hotKeyDisplayName(0x21, 0x4), QStringLiteral("Shift+PageUp"));
        QCOMPARE(hotKeyDisplayName(0x61), QStringLiteral("Num1"));
        // 未知键回退十六进制码
        QCOMPARE(hotKeyDisplayName(0xAB), QStringLiteral("0xAB"));
    }

    // ---- FluentTokens（2026-11-19 Fluent 改版；2026-12-10 四方向制——
    // 显式钉住默认方向 paper 断言锚点值，不依赖测试机真实设置）----
    void theme_colors_light_and_dark()
    {
        // 本用例是测试进程首个 fluentTheme 消费点：先钉方向，避免读到
        // 测试机真实设置档（方向真源 = CalendarSettings.appearanceTheme）
        setFluentPaletteDirection(QStringLiteral("paper"));
        const FluentTokens light = fluentTheme(false);
        const FluentTokens dark = fluentTheme(true);
        QVERIFY(!light.dark);
        QVERIFY(dark.dark);
        // 基底：宣纸墨朱浅/深窗底（方向主题色值锚点，真源 = 原型/色卡/）
        QCOMPARE(QByteArray(light.bgBase), QByteArray("#F2EEE6"));
        QCOMPARE(QByteArray(dark.bgBase), QByteArray("#211D17"));
        // 卡面：浅色近纸白 / 深色暖墨卡
        QCOMPARE(QByteArray(light.bgCard), QByteArray("#FBF9F4"));
        QCOMPARE(QByteArray(dark.bgCard), QByteArray("#2A2620"));
        // 文本四档齐全（主/次/三级/禁用），主文本浅深反转
        QVERIFY(light.textPrimary && light.textSecondary
                && light.textTertiary && light.textDisabled);
        QVERIFY(dark.textPrimary && dark.textSecondary
                && dark.textTertiary && dark.textDisabled);
        QCOMPARE(QByteArray(dark.textPrimary), QByteArray("#EDE6D8"));
        QVERIFY(QByteArray(light.textPrimary) != QByteArray(dark.textPrimary));
        // 主色：宣纸墨朱浅=朱砂深档（白字实底）；深=朱砂亮档（墨字实底）
        QCOMPARE(QByteArray(light.accent), QByteArray("#A63D2B"));
        QCOMPARE(QByteArray(dark.accent), QByteArray("#D0764F"));
        QCOMPARE(QByteArray(light.onAccent), QByteArray("#FFFFFF"));
        QCOMPARE(QByteArray(dark.onAccent), QByteArray("#1C1A17"));
        // 低透明选区底（#AARRGGBB）与描边/分隔线齐全
        QVERIFY(QByteArray(light.accentSoft).startsWith("#"));
        QVERIFY(light.cardStroke && *light.cardStroke);
        QVERIFY(dark.cardStroke && *dark.cardStroke);
        QVERIFY(light.divider && *light.divider);
        QVERIFY(dark.divider && *dark.divider);
        // 控件四态齐全（底/描边/悬停/按下）
        QVERIFY(light.ctrlBg && light.ctrlBorder && light.ctrlHover && light.ctrlPressed);
        QVERIFY(dark.ctrlBg && dark.ctrlBorder && dark.ctrlHover && dark.ctrlPressed);
        // 错误/成功语义 + 滚动条两档齐全
        QVERIFY(light.errText && light.errBg && light.successText);
        QVERIFY(dark.errText && dark.errBg && dark.successText);
        QVERIFY(light.scrollThumb && light.scrollThumbHover);
        QVERIFY(dark.scrollThumb && dark.scrollThumbHover);
    }

    // ---- Translator 内联辅助 ----
    void api_base_url_normalize()
    {
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral(" https://api.x.com/v1/ ")),
                 QStringLiteral("https://api.x.com/v1"));
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral("https://h///")),
                 QStringLiteral("https://h"));
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral("  ")), QString());
    }

    void api_format_and_endpoint()
    {
        // 设置存储值 → 枚举，未知值回退 OpenAI
        QCOMPARE(apiFormatFromSetting(QStringLiteral("anthropic")), ApiFormat::Anthropic);
        QCOMPARE(apiFormatFromSetting(QStringLiteral("openai")), ApiFormat::OpenAI);
        QCOMPARE(apiFormatFromSetting(QString()), ApiFormat::OpenAI);

        const QString base = QStringLiteral("https://api.x.com");
        QCOMPARE(apiEndpointPath(ApiFormat::OpenAI, base),
                 QStringLiteral("/chat/completions"));
        // Anthropic：兼容服务常挂 …/anthropic 前缀
        QCOMPARE(apiEndpointPath(ApiFormat::Anthropic,
                                 QStringLiteral("https://api.deepseek.com/anthropic")),
                 QStringLiteral("/v1/messages"));
        // base 已以 /v1 结尾时不重复追加
        QCOMPARE(apiEndpointPath(ApiFormat::Anthropic, QStringLiteral("https://x.com/v1")),
                 QStringLiteral("/messages"));
    }

    // ---- Translator 请求体构造（双协议纯函数，单一实现源） ----
    void translator_build_request_body()
    {
        // OpenAI：messages = [system, user]，thinking 字段随 disableThinking 取舍
        const QJsonObject o = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::OpenAI, "m1", "SYS", "TEXT", true)).object();
        QCOMPARE(o.value("model").toString(), QStringLiteral("m1"));
        QCOMPARE(o.value("messages").toArray().size(), 2);
        QCOMPARE(o.value("messages").toArray()[0].toObject().value("role").toString(),
                 QStringLiteral("system"));
        QCOMPARE(o.value("messages").toArray()[1].toObject().value("content").toString(),
                 QStringLiteral("TEXT"));
        QVERIFY(o.contains("thinking"));

        const QJsonObject o2 = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::OpenAI, "m1", "SYS", "T", false)).object();
        QVERIFY(!o2.contains("thinking"));

        // Anthropic：system 独立于 messages、max_tokens 必填、messages 只有 user
        const QJsonObject a = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::Anthropic, "m2", "SYS", "TEXT", true)).object();
        QCOMPARE(a.value("system").toString(), QStringLiteral("SYS"));
        QCOMPARE(a.value("max_tokens").toInt(), 8192);
        QCOMPARE(a.value("messages").toArray().size(), 1);
        QVERIFY(a.contains("thinking"));

        const QJsonObject a2 = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::Anthropic, "m2", "SYS", "T", false)).object();
        QVERIFY(!a2.contains("thinking"));
    }

    // ---- Translator 动作提示词（翻译 / 解释 / 总结 / 改写） ----
    void translator_action_prompts()
    {
        // 翻译（OCR 来源）：保留 from→to 指令与 OCR 容错说明
        const QString tr = translateActionPrompt(LlmAction::Translate, "en", "zh", true);
        QVERIFY(tr.contains("Translate"));
        QVERIFY(tr.contains("OCR"));
        QVERIFY(tr.contains("Chinese"));
        // 解释 / 总结：输出语言 = 目标语言
        QVERIFY(translateActionPrompt(LlmAction::Explain, "auto", "zh", false).contains("Chinese"));
        QVERIFY(translateActionPrompt(LlmAction::Summarize, "auto", "en", false).contains("English"));
        // 改写：保持原文语言
        QVERIFY(translateActionPrompt(LlmAction::Rewrite, "en", "zh", false)
                    .contains("original language"));
        // 动作键往返 + 未知键回退翻译 + 下拉项数量
        QCOMPARE(llmActionKey(llmActionFromKey(QStringLiteral("rewrite"))),
                 QStringLiteral("rewrite"));
        QVERIFY(llmActionFromKey(QStringLiteral("bogus")) == LlmAction::Translate);
        QCOMPARE(llmActionNames().size(), 4);
    }

    // ---- Translator <think> 思维链兜底清洗（抽取的纯函数 stripThinkChain） ----
    void translator_think_absent_passthrough()
    {
        // 无 think 标签：原样返回（含空串）
        QCOMPARE(stripThinkChain(QStringLiteral("Hello world")), QStringLiteral("Hello world"));
        QCOMPARE(stripThinkChain(QStringLiteral("a < b 但没有 think 标签")),
                 QStringLiteral("a < b 但没有 think 标签"));
        QVERIFY(stripThinkChain(QString()).isEmpty());
    }

    void translator_think_complete_block_stripped()
    {
        // 完整 <think>…</think>：取闭合标签之后的正文
        QCOMPARE(stripThinkChain(QStringLiteral("<think>推理过程</think>答案")),
                 QStringLiteral("答案"));
        // 空 think 块（<think></think>）同样剥离
        QCOMPARE(stripThinkChain(QStringLiteral("<think></think>结果")),
                 QStringLiteral("结果"));
    }

    void translator_think_multi_and_nested()
    {
        // 多段 think：取最后一个闭合标签之后（lastIndexOf 语义），段间正文一并丢弃
        QCOMPARE(stripThinkChain(QStringLiteral("<think>a</think>中间<think>b</think>结尾")),
                 QStringLiteral("结尾"));
        // 嵌套形态：内层闭合不算数，仍取最后一个 </think> 之后
        QCOMPARE(stripThinkChain(QStringLiteral("<think>a<think>b</think>c</think>d")),
                 QStringLiteral("d"));
        // 只有闭合标签（无开标签）也取其后正文
        QCOMPARE(stripThinkChain(QStringLiteral("a</think>b")), QStringLiteral("b"));
    }

    void translator_think_unclosed_truncated()
    {
        // 半截标签（流式截断态）：只有 <think> 无闭合 → 原逻辑视为空结果
        QVERIFY(stripThinkChain(QStringLiteral("前言<think>只写了一半")).isEmpty());
        QVERIFY(stripThinkChain(QStringLiteral("<think>")).isEmpty());
        // 闭合标签后无正文：同样空结果（调用方按"API 返回空结果"报错）
        QVERIFY(stripThinkChain(QStringLiteral("<think>r</think>")).isEmpty());
    }

    void translator_think_whitespace_and_case()
    {
        // 不做 trim：剥离后的空白原样保留，去空白由调用方（onReplyFinished）负责
        QCOMPARE(stripThinkChain(QStringLiteral("<think>r</think>  答案  ")),
                 QStringLiteral("  答案  "));
        // 标签匹配大小写敏感：大写 <THINK> 形态不识别，原样保留
        QCOMPARE(stripThinkChain(QStringLiteral("<THINK>x</THINK>答案")),
                 QStringLiteral("<THINK>x</THINK>答案"));
    }

    // ---- UpdateChecker 版本比较与安装包直链筛选（抽取的纯函数） ----
    void update_version_higher_detected()
    {
        // 更高版本：普通三段 / "v" 前缀容错 / 段数差补 0
        QVERIFY(isNewerThan(QStringLiteral("0.6.0"), QStringLiteral("0.5.2")));
        QVERIFY(isNewerThan(QStringLiteral("v0.6.0"), QStringLiteral("0.5.2")));
        QVERIFY(isNewerThan(QStringLiteral("0.5"), QStringLiteral("0.4.9")));
        QVERIFY(isNewerThan(QStringLiteral("1.0.0"), QStringLiteral("0.9.9")));
        // 主版本相同比次版本、次版本相同比补丁
        QVERIFY(isNewerThan(QStringLiteral("0.5.10"), QStringLiteral("0.5.9")));
        QVERIFY(isNewerThan(QStringLiteral("0.6"), QStringLiteral("0.5.99")));
    }

    void update_version_equal_or_lower_ignored()
    {
        QVERIFY(!isNewerThan(QStringLiteral("0.5.2"), QStringLiteral("0.5.2")));   // 相等
        QVERIFY(!isNewerThan(QStringLiteral("v0.5.2"), QStringLiteral("0.5.2"))); // 前缀归一后相等
        QVERIFY(!isNewerThan(QStringLiteral("0.5.1"), QStringLiteral("0.5.2")));  // 更低
        QVERIFY(!isNewerThan(QStringLiteral("0.4"), QStringLiteral("0.5.2")));   // 更低（段数差）
        QVERIFY(!isNewerThan(QStringLiteral("0.5.1.9"), QStringLiteral("0.5.2"))); // 段数多但更低
    }

    void update_version_malformed_not_newer()
    {
        // 解析失败（预发布标签/非数字段/空串）→ 一律不比当前新（宁可不提示不误报）
        QVERIFY(!isNewerThan(QStringLiteral("0.6.0-beta.1"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("release"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("0.6.x"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QString(), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("0.6.0"), QString())); // 当前版本解析失败同样不报
        QVERIFY(!isNewerThan(QString(), QString()));
    }

    void update_installer_url_from_assets()
    {
        // assets 命中 GoodyBox-Setup-*.exe → 返回首个命中的 API 资产端点 url
        //（私有仓下 web 直链 browser_download_url 对 fine-grained token 拒收，
        // API 端点 octet-stream 公开/私有双通，2026-12-11 实证）
        QJsonArray assets;
        assets.append(QJsonObject{
            {"name", QStringLiteral("GoodyBox-Setup-0.6.0.exe")},
            {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/1")}});
        assets.append(QJsonObject{{"name", QStringLiteral("Source code (zip)")}});
        QCOMPARE(installerUrlFromAssets(assets),
                 QStringLiteral("https://api.github.com/repos/x/y/releases/assets/1"));

        // 非 Setup 资产（源码包/校验文件）不命中
        QJsonArray nonSetup;
        nonSetup.append(QJsonObject{{"name", QStringLiteral("goodybox-0.6.0.zip")},
                                    {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/2")}});
        QVERIFY(installerUrlFromAssets(nonSetup).isEmpty());

        // 无 assets / 有资产但缺 url → 空（上层仅提示跳转下载页）
        QVERIFY(installerUrlFromAssets(QJsonArray{}).isEmpty());
        QJsonArray noUrl;
        noUrl.append(QJsonObject{{"name", QStringLiteral("GoodyBox-Setup-1.exe")}});
        QVERIFY(installerUrlFromAssets(noUrl).isEmpty());

        // 首个资产不匹配时继续向后找；匹配大小写不敏感
        QJsonArray later;
        later.append(QJsonObject{{"name", QStringLiteral("SHA256SUMS")}});
        later.append(QJsonObject{{"name", QStringLiteral("goodybox-setup-0.7.0.exe")},
                                 {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/3")}});
        QCOMPARE(installerUrlFromAssets(later),
                 QStringLiteral("https://api.github.com/repos/x/y/releases/assets/3"));
    }

    // ---- DshDesktopSetupService 官方 feed 解析/续传判定/摘要比对（T-083 纯函数） ----
    void dsh_desktop_setup_parsing()
    {
        // 真实 stable feed 结构（折叠标量 >-；2026-11-30 实取 0.2.2-rc.5）
        const QString feed = QStringLiteral(
            "# dsh-feed-origin: stable\n"
            "version: 0.2.2-rc.5\n"
            "files:\n"
            "  - url: >-\n"
            "      https://download.deepseek.com/dsh-desk/bin/win-x64/stable/deepseek-harness-0.2.2-rc.5-win-x64.exe\n"
            "    size: 299594368\n"
            "    sha512: >-\n"
            "      fuoQRNZstCSpgmXpmrUrEtx4+dQ0VJg0zkBtMBFqP8E772upeG6Wx3aR+3D2mD57QGCqa+S7u8h5l1x1l6SxIg==\n"
            "path: >-\n"
            "  https://download.deepseek.com/dsh-desk/bin/win-x64/stable/deepseek-harness-0.2.2-rc.5-win-x64.exe\n"
            "sha512: >-\n"
            "  fuoQRNZstCSpgmXpmrUrEtx4+dQ0VJg0zkBtMBFqP8E772upeG6Wx3aR+3D2mD57QGCqa+S7u8h5l1x1l6SxIg==\n"
            "stagingPercentage: 100\n"
            "releaseDate: '2026-11-18T10:15:27.912Z'\n");
        const DshDesktopRelease rel = parseStableFeedYaml(feed);
        QVERIFY(rel.isValid());
        QCOMPARE(rel.version, QStringLiteral("0.2.2-rc.5"));
        QCOMPARE(rel.url,
                 QStringLiteral("https://download.deepseek.com/dsh-desk/bin/win-x64/stable/deepseek-harness-0.2.2-rc.5-win-x64.exe"));
        QCOMPARE(rel.size, qint64(299594368));
        QCOMPARE(rel.sha512Base64,
                 QStringLiteral("fuoQRNZstCSpgmXpmrUrEtx4+dQ0VJg0zkBtMBFqP8E772upeG6Wx3aR+3D2mD57QGCqa+S7u8h5l1x1l6SxIg=="));

        // 顶层 path/sha512 兜底（files 块缺失的极简形态，单行标量）
        const DshDesktopRelease minimal = parseStableFeedYaml(QStringLiteral(
            "version: 1.2.3\n"
            "path: https://host/dsh.exe\n"
            "sha512: AA==\n"
            "size: 42\n"));
        QVERIFY(minimal.isValid());
        QCOMPARE(minimal.url, QStringLiteral("https://host/dsh.exe"));
        QCOMPARE(minimal.sha512Base64, QStringLiteral("AA=="));
        QCOMPARE(minimal.size, qint64(42));

        // 垃圾文本 → 无效（start() 走重试/失败出口，不下载）
        QVERIFY(!parseStableFeedYaml(QStringLiteral("")).isValid());
        QVERIFY(!parseStableFeedYaml(QStringLiteral("<html>404</html>")).isValid());
        QVERIFY(!parseStableFeedYaml(QStringLiteral("version: 1.0\n")).isValid());

        // 断点续传响应分类：206 续写 / 200 整包重来 / 其余断点失效
        QVERIFY(resumeVerdict(206) == ResumeVerdict::Append);
        QVERIFY(resumeVerdict(200) == ResumeVerdict::FullBodyRestart);
        QVERIFY(resumeVerdict(416) == ResumeVerdict::RangeInvalidRestart);
        QVERIFY(resumeVerdict(0) == ResumeVerdict::RangeInvalidRestart);

        // SHA-512 摘要比对（"abc" 的标准摘要）；长度不等/错值不通过
        const QByteArray abc = QByteArrayLiteral("abc");
        QVERIFY(verifySha512Base64(
            QCryptographicHash::hash(abc, QCryptographicHash::Sha512),
            QStringLiteral("3a81oZNherrMQXNJriBBMRLm+k6JqX6iCp7u5ktV05ohkpkqJ0/"
                           "BqDa6PCOj/uu9RU1EI2Q86A4qmslPpUyknw==")));
        QVERIFY(!verifySha512Base64(
            QCryptographicHash::hash(abc, QCryptographicHash::Sha512),
            QStringLiteral("AAAA")));
        QVERIFY(!verifySha512Base64(
            QCryptographicHash::hash(abc, QCryptographicHash::Sha512),
            QStringLiteral("not base64 !!!")));
        QVERIFY(!verifySha512Base64(
            QCryptographicHash::hash(abc, QCryptographicHash::Md5),
            QStringLiteral("3a81oZNherrMQXNJriBBMRLm+k6JqX6iCp7u5ktV05ohkpkqJ0/"
                           "BqDa6PCOj/uu9RU1EI2Q86A4qmslPpUyknw==")));

        // 安装位路径（per-user %LOCALAPPDATA%\Programs\DeepSeek Harness\）
        QCOMPARE(dshDesktopExePath(QStringLiteral("C:/Users/u/AppData/Local")),
                 QStringLiteral("C:/Users/u/AppData/Local/Programs/DeepSeek Harness/DeepSeek Harness.exe"));
        QCOMPARE(dshDesktopExePath(QString()),
                 QStringLiteral("/Programs/DeepSeek Harness/DeepSeek Harness.exe"));
    }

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
        QCOMPARE(Paths::dshSetupDir(), legacyRoot + QStringLiteral("/dsh-setup"));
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

    // ---- T-089：代办三色状态判定（白等待/绿完成/红超时；完成态优先） ----
    void todo_visual_state_matrix()
    {
        const QDate today(2026, 11, 30);
        const QTime now(15, 0, 0);
        CalendarTaskItem plain; // 无时间未完成
        plain.text = QStringLiteral("全天代办");

        // done 恒绿（含往日、含带时间）
        CalendarTaskItem doneItem;
        doneItem.text = QStringLiteral("x");
        doneItem.done = true;
        QCOMPARE(todoVisualState(doneItem, today, today, now), TodoVisualState::Done);
        QCOMPARE(todoVisualState(doneItem, today.addDays(-3), today, now),
                 TodoVisualState::Done);

        // 往日未完成 → 红
        CalendarTaskItem past;
        past.text = QStringLiteral("x");
        QCOMPARE(todoVisualState(past, today.addDays(-1), today, now),
                 TodoVisualState::Overdue);
        QCOMPARE(todoVisualState(past, today.addDays(-30), today, now),
                 TodoVisualState::Overdue);

        // 今天带时间：未到点 = 白，过点 = 红
        CalendarTaskItem timed;
        timed.text = QStringLiteral("x");
        timed.time = QStringLiteral("14:00");
        QCOMPARE(todoVisualState(timed, today, today, QTime(13, 59, 0)),
                 TodoVisualState::Waiting);
        QCOMPARE(todoVisualState(timed, today, today, QTime(14, 0, 0)),
                 TodoVisualState::Waiting); // 恰到点不算超时（严格小于）
        QCOMPARE(todoVisualState(timed, today, today, QTime(14, 0, 1)),
                 TodoVisualState::Overdue);
        // 今天无时间 = 全天等待
        QCOMPARE(todoVisualState(plain, today, today, now), TodoVisualState::Waiting);
        // 未来日期 = 白（done 已验绿）
        QCOMPARE(todoVisualState(plain, today.addDays(2), today, now),
                 TodoVisualState::Waiting);
        // 坏时间串当无时间处理
        CalendarTaskItem badTime;
        badTime.text = QStringLiteral("x");
        badTime.time = QStringLiteral("25:99");
        QCOMPARE(todoVisualState(badTime, today, today, now), TodoVisualState::Waiting);
    }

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

    // ---- Settings：注入式实例读写与非法值回退 ----
    void settings_injected_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.filePath("test.ini"));

        s.setCaptureHotKeyVk(0x71); // F2
        QCOMPARE(s.captureHotKeyVk(), quint32(0x71));
        // 非法值（0 / 越界）读取时回退默认 F1——否则 vk=0 会传进 RegisterHotKey
        s.setCaptureHotKeyVk(0);
        QCOMPARE(s.captureHotKeyVk(), quint32(0x70));
        s.setCaptureHotKeyVk(0xFFFF);
        QCOMPARE(s.captureHotKeyVk(), quint32(0x70));

        // 划词热键同规则（默认 Ctrl+T，T-097 批注改版）
        s.setSelectionTranslateHotKey(0x59 /* Y */, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyVk(), quint32(0x59));
        s.setSelectionTranslateHotKey(0, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyVk(), quint32(0x54));

        // 持久化：同路径重新打开读到已保存值（T-120 起 apiBaseUrl() 优先读
        // GAH config.json provider 节，会遮住注入实例的 INI 往返——INI 语义
        // 改用 Raw 口径断言；apiBaseUrl() 的 config 优先由智能体设置链路消费）
        s.setApiBaseUrl(QStringLiteral("https://example.com/v1"));
        Settings s2(dir.filePath("test.ini"));
        QCOMPARE(s2.apiBaseUrlRaw(), QStringLiteral("https://example.com/v1"));
    }

    void settings_hotkey_modifiers_validated()
    {
        // 修饰键合法性校验（R3 #13；T-097 起有设置 UI，ini 手改仍需读侧兜底）：
        // 只认 MOD_ALT|MOD_CONTROL|MOD_SHIFT|MOD_WIN 的非零组合，
        // 0（无修饰键全局吞键）与含未知位回退默认
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.filePath("test_mod.ini"));

        s.setSelectionTranslateHotKey(0x54, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));
        s.setSelectionTranslateHotKey(0x54, 0);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));
        s.setSelectionTranslateHotKey(0x54, 0x10 /* 未知位 */);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));

    }

    // ---- ActivityStore：JSONL 落盘 / meta 首建 / 保留期清理 ----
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
            QVERIFY(QFileInfo::exists(dayDir + "/meta.json")); // 日目录首建自带 meta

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

    // ---- Settings：monitor/* 键读写与钳制 ----
    void settings_monitor_keys()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ini = dir.filePath("settings_monitor.ini");
        {
            Settings s(ini);
            QVERIFY(!s.monitorEnabled()); // 默认关闭
            s.setMonitorEnabled(true);
            s.setMonitorIdleThresholdSec(5);  // 低于下限 → 钳到 10
            s.setMonitorRetentionDays(99999); // 超上限 → 钳到 3650
            s.setMonitorOcrSnapshot(true);
        }
        Settings s(ini);
        QVERIFY(s.monitorEnabled());
        QCOMPARE(s.monitorIdleThresholdSec(), 10);
        QCOMPARE(s.monitorRetentionDays(), 3650);
        QVERIFY(s.monitorOcrSnapshot());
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

    // ---- ActivityStore：当日 meta 保留 / 无 meta 首建 + 满 64 行阈值自动移交 ----
    void activity_store_meta_preserved_and_threshold_flush()
    {
        QTemporaryDir base;
        QVERIFY(base.isValid());
        const QString dayDir =
            base.path() + QLatin1Char('/') + QDate::currentDate().toString("yyyy-MM-dd");

        // 场景一：预置当日 meta（summarized:true）→ 写入后不被覆盖（补账进度不丢）
        QVERIFY(QDir().mkpath(dayDir));
        {
            QFile m(dayDir + QStringLiteral("/meta.json"));
            QVERIFY(m.open(QIODevice::WriteOnly));
            m.write("{\"version\":1,\"summarized\":true}");
        }
        {
            ActivityStore store(base.path());
            store.start();
            store.append(QStringLiteral("keys"), QJsonObject{{"ts", 1}});
            store.flushBlocking();
        }
        {
            QFile m(dayDir + QStringLiteral("/meta.json"));
            QVERIFY(m.open(QIODevice::ReadOnly));
            const QJsonObject meta = QJsonDocument::fromJson(m.readAll()).object();
            QCOMPARE(meta.value("summarized").toBool(), true);
            QCOMPARE(meta.value("version").toInt(), 1);
        }

        // 场景二：无 meta → worker 首写自建 summarized:false
        QTemporaryDir base2;
        QVERIFY(base2.isValid());
        const QString dayDir2 =
            base2.path() + QLatin1Char('/') + QDate::currentDate().toString("yyyy-MM-dd");
        {
            ActivityStore store(base2.path());
            store.start();
            store.append(QStringLiteral("keys"), QJsonObject{{"ts", 1}});
            store.flushBlocking();
            QTRY_VERIFY(QFileInfo::exists(dayDir2 + QStringLiteral("/meta.json")));
        }
        {
            QFile m(dayDir2 + QStringLiteral("/meta.json"));
            QVERIFY(m.open(QIODevice::ReadOnly));
            QCOMPARE(QJsonDocument::fromJson(m.readAll()).object()
                         .value("summarized").toBool(), false);
        }

        // 场景三：缓冲满 64 行 → 立即移交 worker（不调 flushBlocking）
        ActivityStore store3(base2.path());
        store3.start();
        for (int i = 0; i < 63; ++i)
            store3.append(QStringLiteral("keys"), QJsonObject{{"i", i}});
        QCOMPARE(store3.bufferedLines(), 63);
        store3.append(QStringLiteral("keys"), QJsonObject{{"i", 63}}); // 第 64 行触发
        QCOMPARE(store3.bufferedLines(), 0);
        store3.stop();
    }

    // ---- Settings：更多非法值回退 / 钳制 / 术语对平行表 ----
    void settings_more_fallbacks_and_clamps()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ini = dir.filePath("settings_more.ini");
        Settings s(ini);

        // 术语对：空对在写入侧剔除，平行表不串位
        const QList<Settings::TermPair> terms{
            {QStringLiteral("GPU"), QStringLiteral("显卡")},
            {QString(), QStringLiteral("空源")},
            {QStringLiteral("空译"), QString()},
            {QStringLiteral("LLM"), QStringLiteral("大模型")}};
        s.setTranslateTerms(terms);
        const QList<Settings::TermPair> back = s.translateTerms();
        QCOMPARE(back.size(), 2);
        QCOMPARE(back.at(0).first, QStringLiteral("GPU"));
        QCOMPARE(back.at(0).second, QStringLiteral("显卡"));
        QCOMPARE(back.at(1).first, QStringLiteral("LLM"));
        QCOMPARE(back.at(1).second, QStringLiteral("大模型"));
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

    // ============================================================
    // T-054：桌面日历（照搬 rlqd 复刻）——农历引擎 / 布局 / 存储 / 设置
    // ============================================================

    // 节日锚点（solarlunar 权威库逐日真值校验，见 temp_scripts/script_gen_lunar_truth.js）
    void chinese_calendar_festival_anchors()
    {
        QCOMPARE(ChineseCalendar::festival(QDate(2020, 1, 25)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2024, 2, 10)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 1, 29)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 2, 17)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2027, 2, 6)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2028, 1, 26)), QStringLiteral("春节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 10, 6)), QStringLiteral("中秋节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 9, 25)), QStringLiteral("中秋节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2024, 6, 10)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 5, 31)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 6, 19)), QStringLiteral("端午节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 2, 12)), QStringLiteral("元宵节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2025, 1, 28)), QStringLiteral("除夕"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 2, 16)), QStringLiteral("除夕"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 10, 1)), QStringLiteral("国庆节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 12, 25)), QStringLiteral("圣诞节"));
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 11, 16)), QString());
    }

    void chinese_calendar_lunar_dates_and_labels()
    {
        int y = 0, m = 0, d = 0;
        QVERIFY(ChineseCalendar::getLunar(QDate(2026, 11, 16), &y, &m, &d));
        QCOMPARE(y, 2026);
        QCOMPARE(m, 10);
        QCOMPARE(d, 8);
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2026, 11, 16)), QStringLiteral("十月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2026, 11, 16)), QStringLiteral("初八"));
        // 闰月真值：2020 闰四月 / 2023 闰二月 / 2025 闰六月
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2020, 5, 23)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2020, 5, 23)), QStringLiteral("闰四月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2020, 5, 23)), QStringLiteral("初一"));
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2023, 3, 22)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2023, 3, 22)), QStringLiteral("闰二月"));
        QVERIFY(ChineseCalendar::isLeapLunarMonth(QDate(2025, 7, 25)));
        QCOMPARE(ChineseCalendar::lunarMonthName(QDate(2025, 7, 25)), QStringLiteral("闰六月"));
        QCOMPARE(ChineseCalendar::lunarDayName(QDate(2025, 7, 25)), QStringLiteral("初一"));
        // 月初标签（LunarMonth 类；2026-02-17 是春节走 Holiday 分支，取十一月月初）
        const DayLabel label = ChineseCalendar::dayLabel(QDate(2026, 12, 9), true);
        QCOMPARE(label.kind, DayLabelKind::LunarMonth);
        QCOMPARE(label.text, QStringLiteral("农历冬月"));
        // 节气优先于节日/农历
        const DayLabel termLabel = ChineseCalendar::dayLabel(QDate(2026, 11, 7), true);
        QCOMPARE(termLabel.kind, DayLabelKind::SolarTerm);
        QCOMPARE(termLabel.text, QStringLiteral("立冬"));
        const DayLabel festLabel = ChineseCalendar::dayLabel(QDate(2026, 10, 1), true);
        QCOMPARE(festLabel.kind, DayLabelKind::Holiday);
        QCOMPARE(festLabel.text, QStringLiteral("国庆节"));
        // showLunar=false 时普通日不产农历文案
        const DayLabel plain = ChineseCalendar::dayLabel(QDate(2026, 11, 20), false);
        QVERIFY(plain.text.isEmpty());
        // 出表日期不崩溃且返回空
        int y2 = 0, m2 = 0, d2 = 0;
        QVERIFY(!ChineseCalendar::getLunar(QDate(1899, 12, 31), &y2, &m2, &d2));
        QCOMPARE(y2, 0);
    }

    void chinese_calendar_solar_terms_2026()
    {
        // rlqd 同款分钟级近似公式在 2026 年的 24 个节气（与 C# 公式逐日比对）
        const QVector<QPair<QDate, QString>> expected = {
            { QDate(2026, 1, 5), QStringLiteral("小寒") },
            { QDate(2026, 1, 20), QStringLiteral("大寒") },
            { QDate(2026, 2, 4), QStringLiteral("立春") },
            { QDate(2026, 2, 18), QStringLiteral("雨水") },
            { QDate(2026, 3, 5), QStringLiteral("惊蛰") },
            { QDate(2026, 3, 20), QStringLiteral("春分") },
            { QDate(2026, 4, 5), QStringLiteral("清明") },
            { QDate(2026, 4, 20), QStringLiteral("谷雨") },
            { QDate(2026, 5, 5), QStringLiteral("立夏") },
            { QDate(2026, 5, 21), QStringLiteral("小满") },
            { QDate(2026, 6, 6), QStringLiteral("芒种") },
            { QDate(2026, 6, 21), QStringLiteral("夏至") },
            { QDate(2026, 7, 7), QStringLiteral("小暑") },
            { QDate(2026, 7, 23), QStringLiteral("大暑") },
            { QDate(2026, 8, 7), QStringLiteral("立秋") },
            { QDate(2026, 8, 23), QStringLiteral("处暑") },
            { QDate(2026, 9, 7), QStringLiteral("白露") },
            { QDate(2026, 9, 23), QStringLiteral("秋分") },
            { QDate(2026, 10, 8), QStringLiteral("寒露") },
            { QDate(2026, 10, 23), QStringLiteral("霜降") },
            { QDate(2026, 11, 7), QStringLiteral("立冬") },
            { QDate(2026, 11, 22), QStringLiteral("小雪") },
            { QDate(2026, 12, 7), QStringLiteral("大雪") },
            { QDate(2026, 12, 22), QStringLiteral("冬至") }
        };
        for (const auto &e : expected)
            QCOMPARE(ChineseCalendar::solarTerm(e.first), e.second);
        // 非节气日为空
        QVERIFY(ChineseCalendar::solarTerm(QDate(2026, 11, 16)).isEmpty());
    }

    void chinese_calendar_iso_week_number()
    {
        // ISO 8601：2026 W1 起于 2025-12-29（周一）；2026-11-16 在第 47 周
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2025, 12, 29)), 1);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2026, 1, 1)), 1);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2026, 11, 16)), 47);
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2024, 12, 30)), 1); // 2025 W1
        QCOMPARE(ChineseCalendar::weekNumber(QDate(2021, 1, 1)), 53);  // 2020 W53
    }

    void calendar_layout_monday_start_and_hit_test()
    {
        // 2026-11-01 是周日 → skipPartial（首周只有一天则跳过），首格 11-02（周一）
        const CalendarLayout layout(QRect(640, 20, 1260, 795), 2026, 11);
        QCOMPARE(layout.firstCellDate, QDate(2026, 11, 2));
        QCOMPARE(layout.rows, 5);
        QCOMPARE(layout.cellDate(0, 0), QDate(2026, 11, 2));
        QCOMPARE(layout.cellDate(2, 0), QDate(2026, 11, 16));
        QCOMPARE(layout.inDisplayMonth(QDate(2026, 11, 16)), true);
        QCOMPARE(layout.inDisplayMonth(QDate(2026, 10, 31)), false);
        // 命中测试：格内命中、头部按钮命中、格外不命中
        int row = 0, col = 0;
        QDate date;
        QRect cell;
        const QRect c21 = layout.cellRect(2, 1);
        QVERIFY(layout.tryGetCell(c21.center(), &row, &col, &date, &cell));
        QCOMPARE(row, 2);
        QCOMPARE(col, 1);
        QCOMPARE(date, QDate(2026, 11, 17));
        QCOMPARE(layout.tryGetCell(QPoint(-500, -500), &row, &col, &date, &cell), false);
        QVERIFY(!layout.headerButtons.isEmpty());
        QCOMPARE(layout.headerButtons.size(), 3); // T-056 后 3 按钮（翻页+调整，其余入设置页）
        const int hit = layout.hitHeader(layout.headerButtons.at(2).center());
        QCOMPARE(hit, 2);
        QCOMPARE(layout.hitHeader(QPoint(-1, -1)), -1);
        // 周日开月的 skipPartial：2026-02-01 是周日 → 首格 02-02
        const CalendarLayout feb(QRect(0, 0, 1260, 795), 2026, 2);
        QCOMPARE(feb.firstCellDate, QDate(2026, 2, 2));
    }

    void calendar_task_store_roundtrip_and_legacy()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 新格式 JSON 往返
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            tasks.append({ QStringLiteral("写周报"), false, QStringLiteral("09:00") });
            tasks.append({ QStringLiteral("已完成的待办"), true, {} });
            store.set(QDate(2026, 11, 16), tasks);
            const QString json = store.exportJson();
            CalendarTaskStore parsed;
            QVERIFY(parsed.fromJson(json));
            const QVector<CalendarTaskItem> back = parsed.get(QDate(2026, 11, 16));
            QCOMPARE(back.size(), 2);
            QCOMPARE(back.at(0).text, QStringLiteral("写周报"));
            QCOMPARE(back.at(0).time, QStringLiteral("09:00"));
            QCOMPARE(back.at(1).done, true);
        }
        // 空列表删除键
        {
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 16), { { QStringLiteral("x"), false, {} } });
            QCOMPARE(store.hasTasks(QDate(2026, 11, 16)), true);
            store.set(QDate(2026, 11, 16), {});
            QCOMPARE(store.hasTasks(QDate(2026, 11, 16)), false);
        }
        // 旧格式（DesktopCal 导出 {"All":[...]}）兼容
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral(
                "{\"All\":[{\"Key\":\"2026-11-18\",\"Value\":[{\"Text\":\"旧格式任务\","
                "\"Done\":false,\"Time\":null}]}]}")));
            const QVector<CalendarTaskItem> tasks = store.get(QDate(2026, 11, 18));
            QCOMPARE(tasks.size(), 1);
            QCOMPARE(tasks.at(0).text, QStringLiteral("旧格式任务"));
        }
        // 非日期键被忽略；非法 JSON 拒绝
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral("{\"hello\":[],\"2026-11-18\":[]}")));
            QCOMPARE(store.hasTasks(QDate(2026, 11, 18)), false);
            QVERIFY(!store.fromJson(QStringLiteral("not json")));
            QVERIFY(!store.fromJson(QStringLiteral("[1,2]")));
        }
        // 合并
        {
            CalendarTaskStore base;
            base.set(QDate(2026, 11, 18), { { QStringLiteral("原任务"), false, {} } });
            CalendarTaskStore patch;
            patch.set(QDate(2026, 11, 19), { { QStringLiteral("新任务"), false, {} } });
            base.mergeFrom(patch);
            QCOMPARE(base.get(QDate(2026, 11, 18)).size(), 1);
            QCOMPARE(base.get(QDate(2026, 11, 19)).size(), 1);
        }
        // 落盘往返（重定向下 settings.json / tasks.json 真实读写）
        {
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 20), { { QStringLiteral("落盘任务"), false, {} } });
            CalendarTaskStore reloaded = CalendarTaskStore::load();
            QCOMPARE(reloaded.get(QDate(2026, 11, 20)).size(), 1);
            QCOMPARE(reloaded.get(QDate(2026, 11, 20)).at(0).text, QStringLiteral("落盘任务"));
            CalendarSettings saved;
            saved.x = 42;
            saved.save();
            QCOMPARE(CalendarSettings::load().x, 42);
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    // ---- T-103 桌面日历外观设置：新键往返 + 旧档缺键兼容 + 透明度钳制 ----
    // 2026-12-10 四方向制：paper/pine/gilt/dusk，旧 id（ink/cloud/sand/
    // obsidian）由 token 表回退 paper，存储层不迁移改写
    void calendar_settings_appearance()
    {
        // JSON 直解：新键往返
        {
            CalendarSettings s;
            s.appearanceTheme = QStringLiteral("dusk");
            s.appearanceOpacity = 45;
            const QJsonObject o = s.toJson();
            CalendarSettings back;
            back.fromJson(o);
            QCOMPARE(back.appearanceTheme, QStringLiteral("dusk"));
            QCOMPARE(back.appearanceOpacity, 45);
        }
        // 旧档缺键 → 默认 paper/100
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{});
            QCOMPARE(back.appearanceTheme, QStringLiteral("paper"));
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 越界值 → 20–100 钳制；旧档已存的主题 id 由渲染端回退（存储原样）
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 5},
                                      {QStringLiteral("AppearanceTheme"),
                                       QStringLiteral("gilt")}});
            QCOMPARE(back.appearanceOpacity, 20);
            QCOMPARE(back.appearanceTheme, QStringLiteral("gilt"));
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 999}});
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 落盘往返（重定向下真实读写）
        {
            QTemporaryDir dataDir;
            QVERIFY(dataDir.isValid());
            CalendarSettings::setDataDirOverride(dataDir.path());
            CalendarSettings saved;
            saved.appearanceTheme = QStringLiteral("dusk");
            saved.appearanceOpacity = 70;
            saved.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.appearanceTheme, QStringLiteral("dusk"));
            QCOMPARE(back.appearanceOpacity, 70);
            CalendarSettings::setDataDirOverride(QString());
        }
    }

    // ---- 四方向主题 token 表（2026-12-10）：四套齐全、明暗两套、锚点色、
    // 新增周末列/待办三色字段、未知 id（含旧 id）回退 paper ----
    void calendar_theme_four_directions()
    {
        const QStringList ids = calendarThemeIds();
        QCOMPARE(ids.size(), 4);
        QVERIFY(ids.contains(QStringLiteral("paper")));
        QVERIFY(ids.contains(QStringLiteral("pine"))); // id 沿用承接老松烟用户
        QVERIFY(ids.contains(QStringLiteral("gilt")));
        QVERIFY(ids.contains(QStringLiteral("dusk")));
        // 方向锚点（深色套）：宣纸墨朱暖墨底 / 松烟青瓷墨松底 / 黛夜鎏金黛夜底 /
        // 暮山紫暮夜底
        QCOMPARE(calendarThemeTokens(QStringLiteral("paper"), true).panelTint,
                 QColor(0x1D, 0x1A, 0x15));
        QCOMPARE(calendarThemeTokens(QStringLiteral("pine"), true).panelTint,
                 QColor(0x17, 0x1D, 0x1A));
        QCOMPARE(calendarThemeTokens(QStringLiteral("gilt"), true).panelTint,
                 QColor(0x0F, 0x14, 0x1C));
        QCOMPARE(calendarThemeTokens(QStringLiteral("dusk"), true).panelTint,
                 QColor(0x16, 0x13, 0x20));
        // 明暗两套确实不同（同方向底板色不同）
        QVERIFY(calendarThemeTokens(QStringLiteral("paper"), false).panelTint
                != calendarThemeTokens(QStringLiteral("paper"), true).panelTint);
        // 新增字段齐全：周末列两色 + 待办三态互不相同且有效
        for (const QString &id : ids) {
            for (const bool dark : {false, true}) {
                const CalendarThemeTokens t = calendarThemeTokens(id, dark);
                QCOMPARE(t.id, id);
                QVERIFY(t.weekendDate.isValid());
                QVERIFY(t.weekendTint.isValid());
                QVERIFY(t.weekendTint.alpha() > 0 && t.weekendTint.alpha() < 64);
                QVERIFY(t.todoWaiting.isValid() && t.todoDone.isValid()
                        && t.todoOver.isValid());
                QVERIFY(t.todoWaiting != t.todoDone);
                QVERIFY(t.todoDone != t.todoOver);
                QVERIFY(t.todoWaiting != t.todoOver);
            }
            // 浅色套待办等待字必须深（浅玻璃上亮字不可读），深色套必须亮
            QVERIFY(calendarThemeTokens(id, false).todoWaiting.lightness() < 128);
            QVERIFY(calendarThemeTokens(id, true).todoWaiting.lightness() > 128);
        }
        // 未知 id 回退默认方向 paper；旧档 id（ink/cloud/sand/obsidian）同落
        QCOMPARE(calendarThemeTokens(QStringLiteral("whatever"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("ink"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("cloud"), false).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("sand"), true).id,
                 QStringLiteral("paper"));
        QCOMPARE(calendarThemeTokens(QStringLiteral("obsidian"), true).id,
                 QStringLiteral("paper"));
        // pine 沿用：展示名已是松烟青瓷
        QCOMPARE(calendarThemeTitle(QStringLiteral("pine")),
                 QStringLiteral("松烟青瓷"));
    }

    // ---- Fluent 方向主题（2026-12-10）：八套表随方向/明暗切换、未知 id
    // 归一化回退 paper、深色套 accent 实底文字为墨字 ----
    void fluent_theme_palette_directions()
    {
        // 设置方向 → token 表随动
        setFluentPaletteDirection(QStringLiteral("gilt"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#2B5378"));
        QCOMPARE(QByteArray(fluentTheme(true).accent), QByteArray("#D9B45C"));
        setFluentPaletteDirection(QStringLiteral("dusk"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#6E5588"));
        // 未知 id（含旧档 id）归一化回退默认方向 paper
        setFluentPaletteDirection(QStringLiteral("ink"));
        QCOMPARE(fluentPaletteDirection(), QStringLiteral("paper"));
        QCOMPARE(QByteArray(fluentTheme(false).accent), QByteArray("#A63D2B"));
        QCOMPARE(QByteArray(fluentTheme(false).bgBase), QByteArray("#F2EEE6"));
        // 深色套 accent 实底文字 = 墨字（亮 accent 上白字过不了 4.5:1）
        QCOMPARE(QByteArray(fluentTheme(true).onAccent), QByteArray("#1C1A17"));
        QCOMPARE(QByteArray(fluentTheme(false).onAccent), QByteArray("#FFFFFF"));
        // 方向缓存口直接可读（BoxRenderer 等消费口）
        QCOMPARE(fluentPaletteDirection(), QStringLiteral("paper"));
        // 明暗结构位仍正确
        QVERIFY(!fluentTheme(false).dark);
        QVERIFY(fluentTheme(true).dark);
    }

    void calendar_task_store_corrupt_file_bad_evidence()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 文件缺失（首次使用）：正常空载，不留 .bad
        {
            const CalendarTaskStore first = CalendarTaskStore::load();
            QCOMPARE(first.all().size(), 0);
            QVERIFY(!QFileInfo::exists(CalendarSettings::tasksPath() + QStringLiteral(".bad")));
        }
        // 损坏档：load 返回空库 + .bad 留证（与 BoxCatalog 坏档自愈同法）
        {
            QFile bad(CalendarSettings::tasksPath());
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            bad.write("{ broken json !!");
            bad.close();
            const CalendarTaskStore recovered = CalendarTaskStore::load();
            QCOMPARE(recovered.all().size(), 0);
            QVERIFY(QFileInfo::exists(CalendarSettings::tasksPath() + QStringLiteral(".bad")));
            // 留证后落盘自愈：新 save 走原子写，load 往返正常
            CalendarTaskStore store;
            store.set(QDate(2026, 11, 21), { { QStringLiteral("重建任务"), false, {} } });
            const CalendarTaskStore reloaded = CalendarTaskStore::load();
            QCOMPARE(reloaded.get(QDate(2026, 11, 21)).size(), 1);
            QCOMPARE(reloaded.get(QDate(2026, 11, 21)).at(0).text, QStringLiteral("重建任务"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendar_task_store_todo_fields_roundtrip()
    {
        // T-088：代办新字段（Id/Remind/Notified）往返；旧格式（无新键）读入
        // 得默认值，无损兼容
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            CalendarTaskItem a;
            a.text = QStringLiteral("带提醒的代办");
            a.time = QStringLiteral("09:30");
            a.id = QStringLiteral("abcd1234");
            a.remindMinutes = 30;
            a.notified = true;
            tasks.append(a);
            CalendarTaskItem b;
            b.text = QStringLiteral("三参聚合初始化兼容");
            tasks.append(b); // {text,done,time} 缺省项走默认成员初始化
            store.set(QDate(2026, 11, 30), tasks);
            const CalendarTaskStore back = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items = back.get(QDate(2026, 11, 30));
            QCOMPARE(items.size(), 2);
            QCOMPARE(items.at(0).id, QStringLiteral("abcd1234"));
            QCOMPARE(items.at(0).remindMinutes, 30);
            QCOMPARE(items.at(0).notified, true);
            QCOMPARE(items.at(1).id, QString());   // 未触碰条目 id 空（懒派发语义）
            QCOMPARE(items.at(1).remindMinutes, -1); // -1 = 跟随全局默认
            QCOMPARE(items.at(1).notified, false);
            // 导出串缺省新键不写出（旧版程序可读、体积不膨胀）：条目 a 显式
            // 非默认 → Remind/Notified 各出现一次且全属 a；条目 b 全默认 →
            // 不产出任何新键
            const QString json = back.exportJson();
            QCOMPARE(json.count(QStringLiteral("\"Remind\"")), 1);
            QCOMPARE(json.count(QStringLiteral("\"Notified\"")), 1);
            QVERIFY(json.contains(QStringLiteral("\"abcd1234\"")));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendar_task_store_card_fields_roundtrip()
    {
        // T-095：卡片双字段（Title/Desc）往返 + 展示回退（title 空回退 text）
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            QVector<CalendarTaskItem> tasks;
            CalendarTaskItem a;
            a.text = QStringLiteral("写周报");
            a.title = QStringLiteral("写周报");
            a.description = QStringLiteral("把本周进展汇总成三段，重点写阻塞项");
            tasks.append(a);
            CalendarTaskItem legacy;
            legacy.text = QStringLiteral("旧档条目"); // 无 title/desc（纯旧档）
            tasks.append(legacy);
            store.set(QDate(2026, 12, 1), tasks);
            const CalendarTaskStore back = CalendarTaskStore::load();
            const QVector<CalendarTaskItem> items = back.get(QDate(2026, 12, 1));
            QCOMPARE(items.size(), 2);
            QCOMPARE(items.at(0).title, QStringLiteral("写周报"));
            QVERIFY(items.at(0).description.contains(QStringLiteral("阻塞项")));
            QCOMPARE(items.at(0).displayTitle(), QStringLiteral("写周报"));
            // 展示回退：旧档 title 空 → displayTitle() = text（唯一口径）
            QCOMPARE(items.at(1).title, QString());
            QCOMPARE(items.at(1).description, QString());
            QCOMPARE(items.at(1).displayTitle(), QStringLiteral("旧档条目"));
            // 缺省键不写出：仅条目 a 产出 Title/Desc 各一次（体积不膨胀）
            const QString json = back.exportJson();
            QCOMPARE(json.count(QStringLiteral("\"Title\"")), 1);
            QCOMPARE(json.count(QStringLiteral("\"Desc\"")), 1);
        }
        // 手写旧格式（无 Title/Desc 键）读入得默认值
        {
            CalendarTaskStore store;
            QVERIFY(store.fromJson(QStringLiteral(
                "{\"2026-11-30\":[{\"Text\":\"纯文本旧档\",\"Done\":false}]}")));
            const QVector<CalendarTaskItem> items = store.get(QDate(2026, 11, 30));
            QCOMPARE(items.size(), 1);
            QCOMPARE(items.at(0).title, QString());
            QCOMPARE(items.at(0).description, QString());
            QCOMPARE(items.at(0).displayTitle(), QStringLiteral("纯文本旧档"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void todo_scheduler_due_rules()
    {
        // 纯函数零磁盘：fromJson 构造样本库（不触真实用户数据），逐条规则校验
        CalendarTaskStore store;
        QVERIFY(store.fromJson(QStringLiteral(
            "{\"2026-11-30\":["
            "{\"Text\":\"基准到期\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"已完成\",\"Done\":true,\"Time\":\"10:00\"},"
            "{\"Text\":\"已提醒\",\"Done\":false,\"Time\":\"10:00\",\"Notified\":true},"
            "{\"Text\":\"全天无时间\",\"Done\":false},"
            "{\"Text\":\"显式静音\",\"Done\":false,\"Time\":\"10:00\",\"Remind\":0},"
            "{\"Text\":\"覆盖全局\",\"Done\":false,\"Time\":\"18:00\",\"Remind\":30},"
            "{\"Text\":\"坏时间串\",\"Done\":false,\"Time\":\"25:99\"}"
            "]}")));
        const auto dueAt = [&](int h, int m, int globalLead) {
            return TodoScheduler::dueTodos(store, QDateTime(QDate(2026, 11, 30), QTime(h, m)),
                                           globalLead);
        };
        // 09:44 未到提前点（10:00 - 15min = 09:45）
        QVERIFY(dueAt(9, 44, 15).isEmpty());
        // 09:50：仅基准条目到期（18:00 覆盖条目未到 17:30）；done/notified/
        // 无时间/静音/坏时间全部跳过
        {
            const QVector<TodoDue> due = dueAt(9, 50, 15);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).index, 0);
            QCOMPARE(due.at(0).remindMinutes, 15);
            QCOMPARE(due.at(0).time, QTime(10, 0));
        }
        // 17:46：覆盖条目（提前 30）与基准条目双双到期
        {
            const QVector<TodoDue> due = dueAt(17, 46, 15);
            QCOMPARE(due.size(), 2);
            const TodoDue override1 = due.at(0).remindMinutes == 30 ? due.at(0) : due.at(1);
            QCOMPARE(override1.remindMinutes, 30); // 条目级覆盖压过全局 15
        }
        // 全局关闸（0）：显式覆盖条目仍提醒，跟随全局的条目静默
        {
            const QVector<TodoDue> due = dueAt(17, 46, 0);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).remindMinutes, 30);
        }
        // 宽限窗（12h）：23:46 时基准条目提醒点已过 14h（超宽限不补弹），
        // 覆盖条目提醒点 17:30 过 6h16m（仍在宽限内，补弹）
        {
            const QVector<TodoDue> due = dueAt(23, 46, 15);
            QCOMPARE(due.size(), 1);
            QCOMPARE(due.at(0).remindMinutes, 30);
        }
        // 有效提前量折叠：负值=跟随全局、0=关、上限钳 720
        {
            CalendarTaskItem it;
            it.remindMinutes = 99999;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), int(TodoScheduler::kMaxLeadMinutes));
            it.remindMinutes = -7;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), 15);
            QCOMPARE(TodoScheduler::effectiveLead(it, 0), 0);
            it.remindMinutes = 0;
            QCOMPARE(TodoScheduler::effectiveLead(it, 15), 0); // 显式 0 压过全局
        }
    }

    void mcp_domain_todo_tools()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据。T-138 直写制：
        // add/complete/edit/delete 直接落 tasks.json（CalendarTaskStore::set
        // 即时落盘）+ payload 带 applied/note；add 不再打 ai 标记（AI 写的=
        // 用户可见待办）；edit 支持 new_date 跨日改期。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-11-30");
        // 参数校验：缺参 / 坏时间 / 坏日期 / id+match 均缺
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("x")},
                            {"time", QStringLiteral("25:99")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}}, &r));
        QVERIFY(r.isError);
        // add：带时间与提前量 → 直接落盘（payload 带 applied 与新条目 id）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("写周报")},
                            {"time", QStringLiteral("10:00")}, {"remind_minutes", 10}},
                &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("applied")).toString(),
                 QStringLiteral("add"));
        const QString addId =
            r.payload.value(QStringLiteral("id")).toString();
        QCOMPARE(addId.size(), 8);
        {
            // 直写语义：条目即时在档，ai=false（T-138 起 AI 写的=用户可见）
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            QCOMPARE(store.get(d).size(), 1);
            QVERIFY(!store.get(d).at(0).ai);
            QCOMPARE(store.get(d).at(0).remindMinutes, 10);
            QCOMPARE(store.get(d).at(0).time, QStringLiteral("10:00"));
        }
        // add：全天代办（无时间）也可入
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("买水果")}}, &r));
        QVERIFY(!r.isError);
        // list：两条俱全，字段齐（ai 字段输出但为 false）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        QString todoId;
        {
            const QJsonArray items = r.payload.value(QStringLiteral("days"))
                                         .toObject().value(day).toArray();
            QCOMPARE(items.size(), 2);
            todoId = items.at(0).toObject().value(QStringLiteral("id")).toString();
            QCOMPARE(todoId, addId); // payload 回填 id 与在档条目同源
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("remind_minutes")).toDouble(), 10.0);
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("time")).toString(),
                    QStringLiteral("10:00"));
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("ai")).toBool(), false);
        }
        // complete by id → 直接生效 done=true；再 complete 用 match 取消完成
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}, {"id", todoId}}, &r));
        QVERIFY(!r.isError);
        {
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate d = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            QVERIFY(store.get(d).at(0).done);
        }
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("周报")},
                            {"done", false}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("days")).toObject().value(day)
                     .toArray().at(0).toObject().value(QStringLiteral("done")).toBool(), false);
        // edit：改时间（10:00 → 14:00）直接生效
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"time", QStringLiteral("14:00")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("days")).toObject().value(day)
                     .toArray().at(0).toObject().value(QStringLiteral("time")).toString(),
                QStringLiteral("14:00"));
        // edit new_date：跨日改期（T-138 新语义）——条目整条移动、保留原 id
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"new_date", QStringLiteral("2026-12-01")}}, &r));
        QVERIFY(!r.isError);
        {
            const CalendarTaskStore store = CalendarTaskStore::load();
            const QDate src = QDate::fromString(day, QStringLiteral("yyyy-MM-dd"));
            const QDate dst = QDate(2026, 12, 1);
            QCOMPARE(store.get(src).size(), 1); // 只剩「买水果」
            QCOMPARE(store.get(dst).size(), 1); // 写周报整条移入
            QCOMPARE(store.get(dst).at(0).id, todoId); // id 保留
            QCOMPARE(store.get(dst).at(0).time, QStringLiteral("14:00"));
        }
        // delete by match → 直接生效
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("水果")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(r.payload.value(QStringLiteral("days")).toObject()
                    .value(day).toArray().isEmpty());
        // 定点操作打不到的条目 → 明确报错（不静默成功）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"id", QStringLiteral("zzzzzzzz")}},
                &r));
        QVERIFY(r.isError);
        // settings 透传：全局默认提前量读写（0..720 钳制）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"remind_lead_minutes", 45}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("remind_lead_minutes")).toDouble(), 45.0);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"remind_lead_minutes", 99999}}, &r));
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("remind_lead_minutes")).toDouble(), 720.0);
        CalendarSettings::setDataDirOverride(QString());
    }

    void mcp_todo_scheduler_ai_invisible()
    {
        // ai 滤网在调度层面的口径（T-122 遗产，服务旧档 ai=true 条目）：
        // TodoScheduler 不对 ai 条目产生提醒。T-138 起 CLI 直写不再打 ai
        // 标记（AI 写的=用户可见），本用例以手工构造 ai 条目守住滤网语义。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        {
            CalendarTaskStore store;
            CalendarTaskItem human;
            human.text = QStringLiteral("人工待办");
            human.time = QStringLiteral("09:00");
            CalendarTaskItem ai;
            ai.text = QStringLiteral("AI 待办");
            ai.time = QStringLiteral("09:00");
            ai.ai = true;
            const QDate d = QDate::currentDate();
            store.set(d, {human, ai});
            const QDateTime now(d, QTime(9, 0, 30)); // 两件的默认提醒均已到点
            const QVector<TodoDue> due =
                TodoScheduler::dueTodos(store, now, 15);
            QCOMPARE(due.size(), 1); // 只剩人工条目（ai 不弹提醒）
            QCOMPARE(due.at(0).text, QStringLiteral("人工待办"));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendarVisibleFilter()
    {
        // 批4：ai 过滤单一出口——isVisibleItem 谓词版（循环形态）与
        // visibleItems 容器版（拷贝滤除形态）：ai 条目滤除、普通条目保留、
        // 空集安全
        CalendarTaskItem human;
        human.text = QStringLiteral("人工待办");
        human.id = QStringLiteral("hum00001");
        CalendarTaskItem ai;
        ai.text = QStringLiteral("AI 待办");
        ai.id = QStringLiteral("ai000001");
        ai.ai = true;
        // 谓词版：ai 不可见、普通可见
        QVERIFY(!isVisibleItem(ai));
        QVERIFY(isVisibleItem(human));
        // 容器版：滤除 ai、保留普通
        const QVector<CalendarTaskItem> vis = visibleItems({human, ai});
        QCOMPARE(vis.size(), 1);
        QCOMPARE(vis.at(0).id, QStringLiteral("hum00001"));
        // 边界：空集与纯 ai 集 → 空集
        QVERIFY(visibleItems({}).isEmpty());
        QVERIFY(visibleItems({ai}).isEmpty());
    }

    void calendarVisibleRowMapping()
    {
        // 回归（2026-12-21 过期待办「MEAS跑代码」无法勾选）：面板 m_items 过滤
        // ai 后行号与 store 全量下标错位——ai 插在前方时按行号直写会改到隐藏
        // 条目。visibleRowToStoreIndex 换算：跳过 ai、越界 -1
        auto mk = [](const QString &text, bool ai = false) {
            CalendarTaskItem t;
            t.text = text;
            t.id = text;
            t.ai = ai;
            return t;
        };
        QVector<CalendarTaskItem> items{mk(QStringLiteral("开题")),
                                        mk(QStringLiteral("开题答辩"), true),
                                        mk(QStringLiteral("Meas跑代码"))};
        QCOMPARE(visibleRowToStoreIndex(items, 0), 0);
        QCOMPARE(visibleRowToStoreIndex(items, 1), 2); // 可见第 2 行 = 全量下标 2
        QCOMPARE(visibleRowToStoreIndex(items, 2), -1);
        QCOMPARE(visibleRowToStoreIndex(items, -1), -1);
        // 按换算下标勾选可见行 1：改到「Meas跑代码」，ai 条目保持未动
        const int at = visibleRowToStoreIndex(items, 1);
        items[at].done = true;
        QVERIFY(items.at(2).done);
        QVERIFY(!items.at(1).done);

        // 重排按可见口径：ai 条目相对位置不变，可见条目落位正确
        QVector<CalendarTaskItem> seq{mk(QStringLiteral("A")),
                                      mk(QStringLiteral("X"), true),
                                      mk(QStringLiteral("B")),
                                      mk(QStringLiteral("Y"), true),
                                      mk(QStringLiteral("C"))};
        reorderVisibleRow(seq, 0, 2); // 可见 [A,B,C] → [B,C,A]
        QCOMPARE(seq.at(0).text, QStringLiteral("X"));
        QCOMPARE(seq.at(1).text, QStringLiteral("B"));
        QCOMPARE(seq.at(2).text, QStringLiteral("Y"));
        QCOMPARE(seq.at(3).text, QStringLiteral("C"));
        QCOMPARE(seq.at(4).text, QStringLiteral("A"));
        reorderVisibleRow(seq, 2, 0); // 可见 [B,C,A] → [A,B,C]
        QStringList visibleOrder;
        for (const CalendarTaskItem &t : visibleItems(seq))
            visibleOrder << t.text;
        QCOMPARE(visibleOrder, QStringList({QStringLiteral("A"), QStringLiteral("B"),
                                            QStringLiteral("C")}));
        QCOMPARE(seq.at(0).text, QStringLiteral("X")); // ai 仍卡原位
        QCOMPARE(seq.at(2).text, QStringLiteral("B"));
        QCOMPARE(seq.at(3).text, QStringLiteral("Y"));
    }

    void calendarExportImportAi()
    {
        // 批4 导出/导入 ai 口径闭合：导出档=用户文件不含 ai 条目；导入档
        // Ai=true 导入后剥离（用户导入条目=用户可见）。盘上 tasks.json 与
        // load() 不受影响（save 全量、fromJson 保 ai 标记——mcp_domain_todo_
        // tools 既有断言锁定）
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        CalendarTaskStore store;
        CalendarTaskItem human;
        human.text = QStringLiteral("人工待办");
        human.id = QStringLiteral("hum00001");
        CalendarTaskItem ai;
        ai.text = QStringLiteral("AI 待办");
        ai.id = QStringLiteral("ai000001");
        ai.ai = true;
        const QDate d(2026, 12, 4);
        store.set(d, {human, ai});
        // 导出不含 ai 条目（正文与 Ai 键都不出现）
        const QString exported = store.exportJson();
        QVERIFY(!exported.contains(QStringLiteral("AI 待办")));
        QVERIFY(!exported.contains(QStringLiteral("Ai")));
        QVERIFY(exported.contains(QStringLiteral("人工待办")));
        // 盘上档仍全量（save 口径不变：ai 条目在档）
        const CalendarTaskStore disk = CalendarTaskStore::load();
        QCOMPARE(disk.get(d).size(), 2);
        QVERIFY(disk.get(d).at(1).ai);
        // 导入档含 Ai=true → 导入后条目在档且 ai=false
        CalendarTaskStore imported;
        QVERIFY(imported.importJson(QStringLiteral(
            "{\"2026-12-05\":[{\"Text\":\"外来待办\",\"Done\":false,\"Ai\":true}]}")));
        QCOMPARE(imported.get(QDate(2026, 12, 5)).size(), 1);
        QVERIFY(!imported.get(QDate(2026, 12, 5)).at(0).ai);
        QCOMPARE(imported.get(QDate(2026, 12, 5)).at(0).text,
                 QStringLiteral("外来待办"));
        // 坏档导入仍返回 false（importJson 复用 fromJson 解析口径）
        CalendarTaskStore bad;
        QVERIFY(!bad.importJson(QStringLiteral("not-json")));
        CalendarSettings::setDataDirOverride(QString());
    }

    void mcp_domain_todo_card_fields()
    {
        // T-095：todo_add/edit 的 title/desc 增参与 todo_list 回显；旧调用方
        // （仅 text）不变。T-138 直写制：add/edit 直接落盘。
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-12-01");
        // add：title+desc → text/title 同值、desc 入库（直写）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"title", QStringLiteral("写周报")},
                            {"desc", QStringLiteral("汇总本周进展，重点写阻塞项")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QString todoId;
        {
            const QJsonArray days = r.payload.value(QStringLiteral("days")).toObject()
                                        .value(day).toArray();
            QCOMPARE(days.size(), 1);
            todoId = days.at(0).toObject().value(QStringLiteral("id")).toString();
            QCOMPARE(days.at(0).toObject().value(QStringLiteral("title")).toString(),
                     QStringLiteral("写周报"));
            QVERIFY(days.at(0).toObject().value(QStringLiteral("desc")).toString()
                        .contains(QStringLiteral("阻塞项")));
        }
        // add 兼容：仅 text（旧调用方）→ title/text 同值写入（新条目统一
        // 有 title；displayTitle 回退只服务旧磁盘档案，见存储槽）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("旧口径条目")}}, &r));
        QVERIFY(!r.isError);
        // list 回显 title/desc
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        const QJsonArray days = r.payload.value(QStringLiteral("days")).toObject()
                                    .value(day).toArray();
        QCOMPARE(days.size(), 2);
        QCOMPARE(days.at(0).toObject().value(QStringLiteral("title")).toString(),
                 QStringLiteral("写周报"));
        QVERIFY(days.at(0).toObject().value(QStringLiteral("desc")).toString()
                    .contains(QStringLiteral("阻塞项")));
        QCOMPARE(days.at(1).toObject().value(QStringLiteral("title")).toString(),
                 QStringLiteral("旧口径条目"));
        QCOMPARE(days.at(1).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("旧口径条目"));
        // edit：title 与 text 同值刷新；desc 传空串 = 清除（各自直写生效）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"title", QStringLiteral("周报定稿")}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId}, {"desc", QString()}}, &r));
        QVERIFY(!r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        const QJsonObject first = r.payload.value(QStringLiteral("days")).toObject()
                                      .value(day).toArray().at(0).toObject();
        QCOMPARE(first.value(QStringLiteral("title")).toString(), QStringLiteral("周报定稿"));
        QCOMPARE(first.value(QStringLiteral("text")).toString(), QStringLiteral("周报定稿"));
        QCOMPARE(first.value(QStringLiteral("desc")).toString(), QString());
        // add 校验：title/text 均缺 → 明确报错
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}}, &r));
        QVERIFY(r.isError);
        // edit 校验：title 显式传空 → 报错（清标题没有语义）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId}, {"title", QString()}}, &r));
        QVERIFY(r.isError);
        CalendarSettings::setDataDirOverride(QString());
    }

    void calendar_settings_roundtrip()
    {
        CalendarSettings s;
        QCOMPARE(s.x, 640);
        QCOMPARE(s.y, 20);
        QCOMPARE(s.width, 1260);
        QCOMPARE(s.height, 795);
        QCOMPARE(s.glassEffect, true);
        QCOMPARE(s.fontScale, 100);
        s.x = 100;
        s.y = 200;
        s.width = 800;
        s.height = 600;
        s.hidden = true;
        s.showLunar = false;
        s.showWeekNumbers = false;
        s.showEvents = false;
        s.glassEffect = false;
        s.fontScale = 135;
        s.showGuide = false;
        s.showNextMonthPill = false;
        s.remindLeadMinutes = 30; // T-088：代办提醒全局默认提前量
        const QJsonObject o = s.toJson();
        CalendarSettings back;
        back.fromJson(o);
        QCOMPARE(back.x, 100);
        QCOMPARE(back.y, 200);
        QCOMPARE(back.width, 800);
        QCOMPARE(back.height, 600);
        QCOMPARE(back.hidden, true);
        QCOMPARE(back.showLunar, false);
        QCOMPARE(back.fontScale, 135);
        QCOMPARE(back.remindLeadMinutes, 30);
        QCOMPARE(back.rect(), QRect(100, 200, 800, 600));
    }

    void box_layout_sizing_snap_pagination_hit()
    {
        // 尺寸纪律：面板宽 = cols×kCellW 整数倍；单页高 = 头部 + rows×kCellH
        const QRect screen(0, 0, 1920, 1080);
        const auto single = BoxLayout::compute(QPoint(1400, 220), 4, 12, screen);
        QCOMPARE(single.rows, 3);            // 12 项 ÷ 4 列 = 3 行
        QCOMPARE(single.pageCount, 1);       // 恰好一页
        QCOMPARE(single.panel.width(), 4 * BoxLayout::kCellW);
        QCOMPARE(single.panel.height(),
                 BoxLayout::kHeaderHeight + 3 * BoxLayout::kCellH); // 无页圆点条

        // 自动增高：条目变多 → 行数增加但不超过屏；超容量翻页（高度含圆点条）
        const auto paged = BoxLayout::compute(QPoint(1400, 220), 4, 40, screen);
        QVERIFY(paged.rows < (40 + 3) / 4);              // 行数被屏幕钳制
        QVERIFY(paged.pageCount >= 2);
        QCOMPARE(paged.panel.height(), BoxLayout::kHeaderHeight
                                           + paged.rows * BoxLayout::kCellH
                                           + BoxLayout::kDotsHeight);

        // 逐项布局：构造与命中
        const BoxLayout layout(paged.panel, 4, 40, 0);
        QCOMPARE(layout.cols, 4);
        QCOMPARE(layout.capacity, layout.cols * layout.rows);
        QCOMPARE(layout.pageCountFor(40, layout.capacity),
                 40 % layout.capacity == 0 ? 40 / layout.capacity : 40 / layout.capacity + 1);
        QCOMPARE(layout.page, 0); // 构造钳制
        QCOMPARE(layout.headerButtons.size(), 3);
        QVERIFY(layout.headerButtons.at(0).left() < layout.headerButtons.at(2).left());
        QCOMPARE(layout.hitHeader(layout.headerButtons.at(1).center()), 1);
        QCOMPARE(layout.hitHeader(QPoint(-1, -1)), -1);
        QCOMPARE(layout.entryIndexAt(layout.cells.at(0).center()), 0);
        QCOMPARE(layout.entryIndexAt(layout.cells.at(layout.capacity - 1).center()),
                 layout.capacity - 1);
        int cell = -1;
        QCOMPARE(layout.hitCell(layout.cells.at(5).center(), &cell), 5);
        QCOMPARE(cell, 5);
        // 空盒：全格无效命中
        const auto emptySz = BoxLayout::compute(QPoint(0, 0), 4, 0, screen);
        const BoxLayout empty(emptySz.panel, 4, 0, 0);
        QCOMPARE(empty.entryIndexAt(empty.cells.at(0).center()), -1);
        QCOMPARE(empty.pageCount, 1);
        // 页钳制 + 圆点可见性（≤9 页画圆点，>9 页画 n/m 文本）
        const BoxLayout clamped(paged.panel, 4, 40, 99);
        QCOMPARE(clamped.page, clamped.pageCount - 1);
        QCOMPARE(clamped.dots.isEmpty(), clamped.pageCount > 9);

        // 拖拽吸附：任意宽度/高度 → 列/行整数（2~8 列）
        QCOMPARE(BoxLayout::snapCols(180), 2);
        QCOMPARE(BoxLayout::snapCols(300), 3);
        QCOMPARE(BoxLayout::snapCols(8 * BoxLayout::kCellW), 8);
        QCOMPARE(BoxLayout::snapCols(9 * BoxLayout::kCellW + 40), 8); // 钳上限
        QCOMPARE(BoxLayout::snapCols(30), 2);                         // 钳下限
        const int rows3 = BoxLayout::snapRows(BoxLayout::kHeaderHeight
                                                  + 3 * BoxLayout::kCellH
                                                  + BoxLayout::kDotsHeight,
                                              true);
        QCOMPARE(rows3, 3);
        const QRect snapped = BoxLayout::snappedRect(QPoint(100, 100), 5, 2, false);
        QCOMPARE(snapped.width(), 5 * BoxLayout::kCellW);
        QCOMPARE(snapped.height(),
                 BoxLayout::kHeaderHeight + 2 * BoxLayout::kCellH); // 无页 → 无圆点条
    }

    void box_catalog_roundtrip_ops_and_bad_file()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        BoxCatalog::setDataDirOverride(dataDir.path());
        // 多盒增改 + 落盘往返
        QString idA, idB;
        {
            BoxCatalog catalog;
            BoxDef a;
            a.name = QStringLiteral("工具");
            a.dir = QStringLiteral("C:\\Users\\x\\Documents\\工具");
            a.x = 1400;
            a.y = 220;
            a.cols = 4;
            idA = catalog.addBox(a);
            BoxDef b;
            b.name = QStringLiteral("下载");
            b.dir = QDir::toNativeSeparators(dataDir.path());
            idB = catalog.addBox(b);
            QVERIFY(!idA.isEmpty() && !idB.isEmpty() && idA != idB);
            catalog.renameBox(idA, QStringLiteral("常用工具"));
            BoxDef updated = a;
            updated.name = QStringLiteral("常用工具");
            updated.x = 1500;
            updated.page = 1;
            updated.cols = 9; // 越界列数入库时钳制
            catalog.updateBox(idA, updated);
            catalog.setHiddenAll(true);
            QCOMPARE(catalog.boxes().size(), 2);
            QCOMPARE(catalog.indexOf(idB), 1);
        }
        {
            const BoxCatalog reloaded = BoxCatalog::load();
            QCOMPARE(reloaded.boxes().size(), 2);
            const BoxDef &a = reloaded.boxes().at(0);
            QCOMPARE(a.id, idA);
            QCOMPARE(a.name, QStringLiteral("常用工具"));
            QCOMPARE(a.x, 1500);
            QCOMPARE(a.page, 1);
            QCOMPARE(a.cols, 8);        // 钳制生效
            QCOMPARE(a.hidden, true);
            QVERIFY(QDir::fromNativeSeparators(a.dir).endsWith(
                QDir::fromNativeSeparators(QStringLiteral("Documents/工具"))));
            const BoxDef &b = reloaded.boxes().at(1);
            QCOMPARE(b.id, idB);
            QCOMPARE(b.dir, QDir::toNativeSeparators(dataDir.path()));
            // 解除绑定不删文件夹（文件夹门户语义核心红线）
            BoxCatalog mutableReload = reloaded;
            mutableReload.removeBox(idB);
            QCOMPARE(mutableReload.boxes().size(), 1);
            QVERIFY(QDir(dataDir.path()).exists()); // 文件夹仍在
        }
        // 托管目录重名顺延（-2），绝不并目录
        {
            const QString base = BoxCatalog::managedDirFor(QStringLiteral("收藏"));
            QVERIFY(QDir().mkpath(base));
            const QString second = BoxCatalog::managedDirFor(QStringLiteral("收藏"));
            QVERIFY(second != base);
            QVERIFY(second.endsWith(QStringLiteral("-2")));
        }
        // 坏档自愈：.bad 留证 + 空载继续（防坏档反复崩溃）
        {
            QFile bad(BoxCatalog::storePath());
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            bad.write("{ broken json !!");
            bad.close();
            const BoxCatalog recovered = BoxCatalog::load();
            QCOMPARE(recovered.boxes().size(), 0);
            QVERIFY(QFileInfo::exists(BoxCatalog::storePath() + QStringLiteral(".bad")));
            BoxCatalog parser;
            QCOMPARE(parser.fromJson(QStringLiteral("not json")), false);
        }
        BoxCatalog::setDataDirOverride(QString());
    }

    // ---- MCP 能力桥工具（T-074 M2）：活动数据读取 / 日报月报落盘往返 ----
    void mcp_activity_daily_streams_and_whitelist()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString monitor = dir.filePath("monitor");
        const QString date = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(QDir(monitor + "/" + date).mkpath("."));
        {
            QFile f(monitor + "/" + date + "/timeline.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("{\"app\":\"editor\",\"secs\":120}\n");
            f.write("{\"app\":\"browser\",\"secs\":300}\n");
            f.close();
        }
        // 单流读取
        goodybox::McpToolResult r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")}, {"date", date}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("ok").toBool(), true);
        QCOMPARE(r.payload.value("streams").toObject().value("timeline")
                     .toObject().value("lines").toArray().size(), 2);
        // 白名单外拒绝（防路径穿越）
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("../secret")}});
        QCOMPARE(r.isError, true);
        // 日期格式非法拒绝
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"date", QStringLiteral("../evil")}});
        QCOMPARE(r.isError, true);
    }

    // activity_daily 时间窗（T-127 批 2，P-121 根修）：since 过滤、尾部语义、
    // 单行截断、总量预算、非法 since、无时间戳行跳过
    void mcp_activity_daily_since_tail_budget()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString monitor = dir.filePath("monitor");
        const QString date = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(QDir(monitor + "/" + date).mkpath("."));
        const QDateTime base(QDate::currentDate(), QTime(8, 0));
        {
            QFile f(monitor + "/" + date + "/timeline.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            // 10:00/11:00/12:00 三段 + 一条无时间戳行（since 下必须跳过）
            for (int h : {10, 11, 12}) {
                const qint64 ms = QDateTime(QDate::currentDate(), QTime(h, 0)).toMSecsSinceEpoch();
                f.write(QStringLiteral("{\"start\":%1,\"end\":%2,\"app\":\"a%3\"}")
                            .arg(ms).arg(ms + 600'000).arg(h).toUtf8());
                f.write("\n");
            }
            f.write("{\"app\":\"no-time\"}\n");
            f.close();
        }

        // since=10:30 → 只留 11:00/12:00（尾部语义取最近，10:00 被滤掉、
        // 无时间戳行跳过）；first_ts/last_ts/count 回显
        goodybox::McpToolResult r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("%1 10:30").arg(date)}});
        QCOMPARE(r.isError, false);
        const QJsonObject stream = r.payload.value(QStringLiteral("streams"))
                                       .toObject().value(QStringLiteral("timeline")).toObject();
        const QJsonArray lines = stream.value(QStringLiteral("lines")).toArray();
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).toString().contains(QStringLiteral("\"a11\"")));
        QVERIFY(lines.at(1).toString().contains(QStringLiteral("\"a12\"")));
        QCOMPARE(stream.value(QStringLiteral("count")).toInt(), 2);
        QCOMPARE(stream.value(QStringLiteral("truncated")).toBool(), false);
        const QString firstTs = stream.value(QStringLiteral("first_ts")).toString();
        QVERIFY(firstTs.contains(QStringLiteral(" 11:10"))); // 行时刻取 end（start+10min）
        QVERIFY(stream.value(QStringLiteral("last_ts")).toString().contains(QStringLiteral(" 12:10")));

        // 尾部语义：max_lines=1 → 只留最近一条（12:00），并标 truncated
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("%1 08:00").arg(date)},
                                 {"max_lines", 1}});
        QCOMPARE(r.isError, false);
        const QJsonObject tail = r.payload.value(QStringLiteral("streams"))
                                     .toObject().value(QStringLiteral("timeline")).toObject();
        QCOMPARE(tail.value(QStringLiteral("lines")).toArray().size(), 1);
        QVERIFY(tail.value(QStringLiteral("lines")).toArray().at(0).toString()
                    .contains(QStringLiteral("\"a12\"")));
        QCOMPARE(tail.value(QStringLiteral("truncated")).toBool(), true);

        // 非法 since → err
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("timeline")},
                                 {"date", date},
                                 {"since", QStringLiteral("2026-12-06T10:30")}});
        QCOMPARE(r.isError, true);

        // 单行截断 400 字符（批 2 收紧自 2000）
        {
            QFile f(monitor + "/" + date + "/keys.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            const QString big = QStringLiteral("{\"ts\":%1,\"text\":\"%2\"}")
                                    .arg(QDateTime(QDate::currentDate(), QTime(9, 0)).toMSecsSinceEpoch())
                                    .arg(QString(1000, QChar('k')));
            f.write(big.toUtf8());
            f.write("\n");
            f.close();
        }
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("keys")}, {"date", date}});
        QCOMPARE(r.isError, false);
        const QString keyLine = r.payload.value(QStringLiteral("streams"))
                                    .toObject().value(QStringLiteral("keys")).toObject()
                                    .value(QStringLiteral("lines")).toArray().at(0).toString();
        QVERIFY(keyLine.size() <= 400 + 8); // 截断上限（容截断标记）

        // 总量预算：同流写入 80 行 × 400 字符 ≈ 32K > 20K → 掐最早的并标 truncated
        {
            QFile f(monitor + "/" + date + "/textlog.jsonl");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            for (int i = 0; i < 80; ++i) {
                const qint64 ms = QDateTime(QDate::currentDate(), QTime(0, 0)).toMSecsSinceEpoch()
                    + i * 60'000;
                f.write(QStringLiteral("{\"ts\":%1,\"text\":\"%2\"}")
                            .arg(ms).arg(QString(380, QChar('t'))).toUtf8());
                f.write("\n");
            }
            f.close();
        }
        r = goodybox::runActivityDaily(
            monitor, QJsonObject{{"stream", QStringLiteral("textlog")}, {"date", date}});
        QCOMPARE(r.isError, false);
        const QJsonObject budgeted = r.payload.value(QStringLiteral("streams"))
                                         .toObject().value(QStringLiteral("textlog")).toObject();
        const QJsonArray budgetLines = budgeted.value(QStringLiteral("lines")).toArray();
        QVERIFY(budgetLines.size() < 80);
        QVERIFY(budgetLines.size() > 0);
        QCOMPARE(budgeted.value(QStringLiteral("truncated")).toBool(), true);
    }

    void mcp_digest_daily_monthly_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString goody = dir.filePath("goody");

        // 日报写入 → 读取往返；日历约定路径核对（dsh/daily/<date>.md）
        const QString date = QStringLiteral("2026-11-21");
        goodybox::McpToolResult r = goodybox::runWriteDailyDigest(
            goody, QJsonObject{{"date", date},
                               {"markdown", QStringLiteral("# 日报\n写了代码")}});
        QCOMPARE(r.isError, false);
        const QString written = r.payload.value("path").toString();
        QVERIFY(written.endsWith(QStringLiteral("/daily/2026-11-21.md"))); // QDir::filePath 恒正斜杠
        r = goodybox::runReadDailyDigest(goody, QJsonObject{{"date", date}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), true);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("写了代码")), true);

        // 未写日期 → exists=false（合法结果非错误）
        r = goodybox::runReadDailyDigest(goody, QJsonObject{{"date", QStringLiteral("2026-11-22")}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), false);

        // 月报写入 → 读取往返（dsh/monthly/<yyyy-MM>.md）
        r = goodybox::runWriteMonthlyDigest(
            goody, QJsonObject{{"year", 2026}, {"month", 11},
                               {"markdown", QStringLiteral("# 11 月月报")}});
        QCOMPARE(r.isError, false);
        r = goodybox::runReadMonthlyDigest(goody, QJsonObject{{"year", 2026}, {"month", 11}});
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("月报")), true);

        // 非法月份拒绝
        r = goodybox::runWriteMonthlyDigest(
            goody, QJsonObject{{"year", 2026}, {"month", 13}, {"markdown", QStringLiteral("x")}});
        QCOMPARE(r.isError, true);
    }

    // ============================================================
    // MCP 域工具入参校验（runDomainTool：非法日期/空参数/路径穿越被拒。
    // 只测校验拒绝路径——各拒绝分支都在触盘/触网之前返回，不碰真实数据）
    // ============================================================
    void mcp_domain_calendar_invalid_dates()
    {
        McpToolResult r;
        // 非法日期：月/日超界（2026-13-45）、非日期串、路径穿越串 → 一律拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("2026-13-45")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(!r.payload.value(QStringLiteral("error")).toString().isEmpty());

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("not-a-date")}}, &r));
        QVERIFY(r.isError);

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("../evil")}}, &r));
        QVERIFY(r.isError);

        // end 早于 start → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_tasks_get"),
                QJsonObject{{"date_start", QStringLiteral("2026-11-20")},
                            {"date_end", QStringLiteral("2026-11-01")}}, &r));
        QVERIFY(r.isError);

        // task_add：空参数（无 date 无 text）与不存在的日（2026-02-30）→ 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_add"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_add"),
                QJsonObject{{"date", QStringLiteral("2026-02-30")},
                            {"text", QStringLiteral("x")}}, &r));
        QVERIFY(r.isError);

        // task_delete：非法日期 → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_calendar_task_delete"),
                QJsonObject{{"date", QStringLiteral("2026-13-01")},
                            {"match", QStringLiteral("x")}}, &r));
        QVERIFY(r.isError);
    }

    void mcp_domain_capture_history_rejections()
    {
        McpToolResult r;
        // 截图历史 month 路径穿越/格式非法 → 拒绝（防 ../evil 拼进目录路径）
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_list"),
                QJsonObject{{"month", QStringLiteral("../evil")}}, &r));
        QVERIFY(r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("error")).toString(),
                 QStringLiteral("month 格式应为 YYYY-MM"));

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_list"),
                QJsonObject{{"month", QStringLiteral("2026-1")}}, &r));
        QVERIFY(r.isError);

        // 截图搜索：空 query → 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_capture_history_search"), QJsonObject{}, &r));
        QVERIFY(r.isError);
    }

    void mcp_domain_digest_and_translate_empty_args()
    {
        McpToolResult r;
        // digest_search：空 query / 全空白 query（先 trim 再判）→ 拒绝
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_search"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_search"),
                QJsonObject{{"query", QStringLiteral("   ")}}, &r));
        QVERIFY(r.isError);

        // translate_text：空文本 → 拒绝（校验先于 Translator 构造，不触网）
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_translate_text"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_translate_text"),
                QJsonObject{{"text", QStringLiteral("  ")}}, &r));
        QVERIFY(r.isError);
    }

    void mcp_domain_unknown_tool_falls_back()
    {
        // 未命中的工具名：runDomainTool 返回 false（协议层回落核心工具），不改 out
        McpToolResult r;
        QVERIFY(!goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_nonexistent_tool"), QJsonObject{}, &r));
        QVERIFY(r.payload.isEmpty());
        QVERIFY(!r.isError);
    }

    // ---- T-150 回补功能面（runDomainTool 分发）：activity_daily 增量读 +
    // digest 四件读写往返——存储根经 Paths override 重定向临时目录，不触真实数据
    void mcp_domain_cli_face_dispatch_roundtrip()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        goodybox::Paths::setDataRootOverride(tmp.path());

        // 活动夹具：monitor/<今天>/timeline.jsonl 两行（ts 一旧一新），since
        // 窗口过滤后只应剩新行（activityRowTimeMs 的 ts 语义）
        const QDate today = QDate::currentDate();
        const QString dayDir = goodybox::Paths::monitorDir() + QStringLiteral("/")
                               + today.toString(QStringLiteral("yyyy-MM-dd"));
        QDir().mkpath(dayDir);
        const qint64 oldMs = QDateTime(today, QTime(6, 0)).toMSecsSinceEpoch();
        const qint64 newMs = QDateTime(today, QTime(8, 5)).toMSecsSinceEpoch();
        {
            QFile f(dayDir + QStringLiteral("/timeline.jsonl"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
            f.write(QStringLiteral("{\"ts\":%1}\n{\"ts\":%2}\n").arg(oldMs).arg(newMs).toUtf8());
        }
        const QString since = today.toString(QStringLiteral("yyyy-MM-dd"))
                              + QStringLiteral(" 08:00");
        goodybox::McpToolResult r;
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_activity_daily"),
                QJsonObject{{"since", since}}, &r));
        QCOMPARE(r.isError, false);
        const QJsonArray timeline = r.payload.value(QStringLiteral("streams"))
                                        .toObject()
                                        .value(QStringLiteral("timeline"))
                                        .toObject()
                                        .value(QStringLiteral("lines"))
                                        .toArray();
        QCOMPARE(timeline.size(), 1);

        // digest 四件经分发读写往返：日报落 dsh/daily/<date>.md、月报落
        // dsh/monthly/<yyyy-MM>.md（桌面日历摘要链路约定路径）
        const QString date = today.toString(QStringLiteral("yyyy-MM-dd"));
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_write_daily"),
                QJsonObject{{"date", date},
                            {"markdown", QStringLiteral("# 日报\nCLI 分发回补")}}, &r));
        QCOMPARE(r.isError, false);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_read_daily"),
                QJsonObject{{"date", date}}, &r));
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("exists").toBool(), true);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("CLI 分发回补")), true);

        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_write_monthly"),
                QJsonObject{{"year", today.year()}, {"month", today.month()},
                            {"markdown", QStringLiteral("# 月报")}}, &r));
        QCOMPARE(r.isError, false);
        QVERIFY(goodybox::runDomainTool(QString(), QString(),
                QStringLiteral("goodybox_digest_read_monthly"),
                QJsonObject{{"year", today.year()}, {"month", today.month()}}, &r));
        QCOMPARE(r.isError, false);
        QCOMPARE(r.payload.value("markdown").toString().contains(QStringLiteral("月报")), true);

        goodybox::Paths::setDataRootOverride(QString());
    }

    // ---- T-120 域拆分（T-138 起九模块 stdio exe 退役，模块目录保留供
    // 内部工具设置页分组）：模块目录 / 分模块工具面 / 旧名别名 ----
    void mcp_module_split_catalog()
    {
        // 模块目录：9 个、id 唯一、中文名非空
        const auto &specs = goodybox::mcpModuleSpecs();
        QCOMPARE(specs.size(), 9);
        QSet<QString> ids;
        for (const auto &s : specs) {
            const QString id = QString::fromLatin1(s.id);
            QVERIFY(!ids.contains(id));
            ids.insert(id);
            QVERIFY(QString::fromLatin1(s.title).size() >= 2);
            QVERIFY(goodybox::mcpModuleSpec(id) != nullptr);
            QVERIFY(goodybox::mcpModuleSpec(id)->id == s.id);
        }
        QVERIFY(goodybox::mcpModuleSpec(QStringLiteral("nope")) == nullptr);

        // 全集（无过滤口径）= 31 件，且与九模块过滤结果的不重复并集全等——
        // 每件核心/域工具都恰属一个模块（拆分不丢工具）
        const QJsonArray allCore = goodybox::mcpToolDescriptors();
        const QJsonArray allDomain = goodybox::domainToolDescriptors();
        QCOMPARE(allCore.size() + allDomain.size(), 31);
        QSet<QString> allNames;
        for (const QJsonValue &v : allCore)
            allNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QJsonValue &v : allDomain)
            allNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(allNames.size(), 31);
        QSet<QString> unionNames;
        for (const QString &id : ids) {
            QSet<QString> perModule;
            for (const QJsonValue &v : goodybox::mcpToolDescriptors(id))
                perModule.insert(v.toObject().value(QStringLiteral("name")).toString());
            for (const QJsonValue &v : goodybox::domainToolDescriptors(id))
                perModule.insert(v.toObject().value(QStringLiteral("name")).toString());
            QVERIFY2(!perModule.isEmpty(), qUtf8Printable(QStringLiteral("模块 %1 工具面为空").arg(id)));
            for (const QString &n : perModule)
                QVERIFY2(!unionNames.contains(n),
                         qUtf8Printable(QStringLiteral("%1 同时属于两个模块").arg(n)));
            unionNames.unite(perModule);
        }
        QCOMPARE(unionNames, allNames);

        // T-150 回补回归：5 件数据工具必须暴露在 CLI 域面（T-138 曾漏登记——
        // 描述符滞留 MCP 死面、CLI 分发缺失，定时归纳任务全数「未知工具」
        // 空转烧满回合上限报 LoopError；capture_screenshot/ocr_image 需 GUI
        // 进程，合法滞留核心面，不在此列）
        const QStringList cliFaceRequired = {
            QStringLiteral("goodybox_activity_daily"),
            QStringLiteral("goodybox_digest_write_daily"),
            QStringLiteral("goodybox_digest_read_daily"),
            QStringLiteral("goodybox_digest_write_monthly"),
            QStringLiteral("goodybox_digest_read_monthly"),
        };
        QSet<QString> domainNames;
        for (const QJsonValue &v : allDomain)
            domainNames.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QString &n : cliFaceRequired)
            QVERIFY2(domainNames.contains(n),
                     qUtf8Printable(QStringLiteral("CLI 域面缺 %1").arg(n)));

        // 改名与别名（5 件）：新名在全集、旧名不在；mcpNormalizeToolName 一一归一
        const QStringList renamed = {
            QStringLiteral("goodybox_capture_ocr_image"),
            QStringLiteral("goodybox_digest_write_daily"),
            QStringLiteral("goodybox_digest_read_daily"),
            QStringLiteral("goodybox_digest_write_monthly"),
            QStringLiteral("goodybox_digest_read_monthly"),
        };
        for (const QString &n : renamed)
            QVERIFY2(allNames.contains(n), qUtf8Printable(QStringLiteral("缺改名工具 %1").arg(n)));
        const QStringList legacy = {
            QStringLiteral("goodybox_ocr_image"),
            QStringLiteral("goodybox_write_daily_digest"),
            QStringLiteral("goodybox_read_daily_digest"),
            QStringLiteral("goodybox_write_monthly_digest"),
            QStringLiteral("goodybox_read_monthly_digest"),
        };
        for (const QString &old : legacy) {
            QVERIFY2(!allNames.contains(old), qUtf8Printable(QStringLiteral("旧名 %1 不应再暴露").arg(old)));
            const QString normalized = goodybox::mcpNormalizeToolName(old);
            QVERIFY2(allNames.contains(normalized),
                     qUtf8Printable(QStringLiteral("别名 %1 → %2 落空").arg(old, normalized)));
        }
        QCOMPARE(goodybox::mcpNormalizeToolName(QStringLiteral("goodybox_todo_list")),
                 QStringLiteral("goodybox_todo_list")); // 未改名原样返回

        // 抽查两个模块的工具面（capture=4 件含 OCR 改名；calendar=5 件全保留旧名）
        QSet<QString> capture;
        for (const QJsonValue &v : goodybox::mcpToolDescriptors(QStringLiteral("capture")))
            capture.insert(v.toObject().value(QStringLiteral("name")).toString());
        for (const QJsonValue &v : goodybox::domainToolDescriptors(QStringLiteral("capture")))
            capture.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(capture.size(), 4);
        QVERIFY(capture.contains(QStringLiteral("goodybox_capture_screenshot")));
        QVERIFY(capture.contains(QStringLiteral("goodybox_capture_ocr_image")));
        QSet<QString> calendar;
        for (const QJsonValue &v : goodybox::domainToolDescriptors(QStringLiteral("calendar")))
            calendar.insert(v.toObject().value(QStringLiteral("name")).toString());
        QCOMPARE(calendar.size(), 5);
        QVERIFY(calendar.contains(QStringLiteral("goodybox_calendar_tasks_get")));
        QVERIFY(calendar.contains(QStringLiteral("goodybox_calendar_settings_set")));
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

    // ---- T-093 全盘秒搜：查询解析 ----
    void search_query_parse()
    {
        // 空查询合法且为空
        SearchQuery q = parseSearchQuery(QString());
        QVERIFY(q.ok);
        QVERIFY(q.isEmpty());
        // 名词 + 三个过滤域各就各位
        q = parseSearchQuery(QStringLiteral("报告 path:文档 ext:docx;pdf size:>1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("报告")});
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("文档")});
        QCOMPARE(q.exts.size(), 2);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL + 1); // 严格大于
        QVERIFY(q.hasSizeFilter());
        // 大小写不敏感的前缀 + 逗号分组 + 点号剥离
        q = parseSearchQuery(QStringLiteral("EXT:.PNG,Jpg"));
        QVERIFY(q.ok);
        QVERIFY(q.nameTerms.isEmpty());
        QCOMPARE(q.exts.size(), 2);
        QVERIFY(q.exts.contains(QStringLiteral("png")));
        QVERIFY(q.exts.contains(QStringLiteral("jpg")));
        // 引号包空格（path:"program files"）
        q = parseSearchQuery(QStringLiteral("path:\"program files\""));
        QVERIFY(q.ok);
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("program files")});
        // 区间与单位变体
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        q = parseSearchQuery(QStringLiteral("size:<=2k"));
        QCOMPARE(q.size.maxBytes, 2048LL);
        QCOMPARE(q.size.minBytes, -1LL);
        // 语法错：ok=false + 中文原因
        q = parseSearchQuery(QStringLiteral("size:abc"));
        QVERIFY(!q.ok);
        QVERIFY(!q.error.isEmpty());
        // 通配符词标记不特殊——通配与否在匹配阶段判（含 * ? 才走通配）
        q = parseSearchQuery(QStringLiteral("*.jp?"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms.size(), 1);
    }

    // ---- T-093：索引增删/路径回溯/快照往返 ----
    void search_index_persistence_roundtrip()
    {
        FileIndex idx;
        // 根（frn5, parent 自身）+ 层级：5 → docs(100) → 报告.docx(101)/notes.txt(102)
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(100, 5, QStringLiteral("docs"), FileIndexEntry::kAttrDirectory);
        idx.upsert(101, 100, QStringLiteral("报告.docx"), 0, 0);
        idx.upsert(102, 100, QStringLiteral("notes.txt"), 0, 500);
        idx.upsert(103, 5, QStringLiteral("Pic.JPG"), 0, 2048);
        QCOMPARE(idx.count(), 5);

        // 路径回溯：中文/大小写原样，卷前缀拼接
        QCOMPARE(idx.pathFor(idx.indexOfFrn(101), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/报告.docx"));
        QCOMPARE(idx.pathFor(idx.indexOfFrn(103), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/Pic.JPG"));

        // 折叠口径：查询用 foldLowerName，匹配走小写池
        QCOMPARE(foldLowerName(QStringLiteral("Pic.JPG")), QStringLiteral("pic.jpg"));

        // 覆盖插入（改名语义）：新名覆盖旧名，条目数不变
        idx.upsert(102, 100, QStringLiteral("notes2.txt"), 0, 500);
        QCOMPARE(idx.count(), 5);
        QCOMPARE(idx.pathFor(idx.indexOfFrn(102), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/notes2.txt"));
        // 摘除：swap-with-last 不留悬垂
        idx.removeByFrn(102);
        QCOMPARE(idx.count(), 4);
        QCOMPARE(idx.indexOfFrn(102), -1);

        // 快照往返：卷签名 + 条目数 + 路径重建逐项一致
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString snap = dir.path() + QStringLiteral("/Q.idx");
        QString err;
        QVERIFY(idx.save(snap, QChar('Q'), 12345, 777, 999, &err));
        FileIndex loaded;
        QChar dl;
        quint64 serial = 0, jid = 0, us = 0;
        QVERIFY(loaded.load(snap, &dl, &serial, &jid, &us));
        QCOMPARE(dl, QChar('Q'));
        QCOMPARE(serial, quint64(12345));
        QCOMPARE(jid, quint64(777));
        QCOMPARE(us, quint64(999));
        QCOMPARE(loaded.count(), idx.count());
        QCOMPARE(loaded.pathFor(loaded.indexOfFrn(101), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/报告.docx"));
        // 校验失败路径：坏 magic / 尾部截断
        QFile bad(snap + QStringLiteral(".bad"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("XXXXXXXX", 8);
        bad.close();
        FileIndex badIdx;
        QVERIFY(!badIdx.load(snap + QStringLiteral(".bad"), &dl, &serial, &jid, &us));
        QFile trunc(snap + QStringLiteral(".trunc"));
        QVERIFY(trunc.open(QIODevice::WriteOnly));
        QFile src(snap);
        QVERIFY(src.open(QIODevice::ReadOnly));
        trunc.write(src.readAll().left(64)); // 只留头，条目缺失
        src.close();
        trunc.close();
        QVERIFY(!badIdx.load(snap + QStringLiteral(".trunc"), &dl, &serial, &jid, &us));
    }

    // ---- T-093：纯查询执行（子串/通配/ext/path/size 双来源） ----
    void search_file_index_matching()
    {
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(100, 5, QStringLiteral("docs"), FileIndexEntry::kAttrDirectory);
        idx.upsert(101, 100, QStringLiteral("报告.docx"), 0, 0); // 尺寸未知 → 懒 stat
        idx.upsert(102, 100, QStringLiteral("notes.txt"), 0, 500);
        idx.upsert(103, 5, QStringLiteral("Pic.JPG"), 0, 2048);

        // 名词子串（大小写不敏感）
        SearchOutcome o = searchFileIndex(idx, QStringLiteral("Q:/"),
                                          parseSearchQuery(QStringLiteral("报告")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).path, QStringLiteral("Q:/docs/报告.docx"));
        QCOMPARE(o.results.at(0).name, QStringLiteral("报告.docx"));
        // 英文大小写
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("PIC")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        // 通配符
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("*.jp?")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        // ext 过滤（含点与大小写变体已在 parse 层归一）
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("ext:jpg")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("Pic.JPG"));
        // path + 名词 AND
        o = searchFileIndex(idx, QStringLiteral("Q:/"),
                            parseSearchQuery(QStringLiteral("path:docs txt")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("notes.txt"));
        // size 过滤：自带尺寸直判（2048 > 1kb 入，500 不入）；未知尺寸 stat
        // 兜底但盘上无此文件 → 0 不入。totalMatches 为 size 过滤前口径
        //（SearchQuery.h 注释：避免对全量未知尺寸条目 stat），results 为过滤后
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("size:>1kb")), 50, 100);
        QCOMPARE(o.totalMatches, 5);
        QCOMPARE(o.results.size(), 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("Pic.JPG"));
        // 多词 AND：都不沾 → 0 命中
        o = searchFileIndex(idx, QStringLiteral("Q:/"),
                            parseSearchQuery(QStringLiteral("foo bar")), 50, 100);
        QCOMPARE(o.totalMatches, 0);
        QVERIFY(o.results.isEmpty());
        // limit 截断：totalMatches 仍为全量命中数
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("o")), 1, 100);
        QCOMPARE(o.totalMatches, 3); // docs/notes.txt/Pic.JPG 名内含 'o'
        QCOMPARE(o.results.size(), 1);
    }

    // ---- T-093：MCP search_files 工具（校验 + 空快照 + 伪造快照） ----
    void mcp_search_files_tool()
    {
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        McpToolResult r;
        // 入参校验：缺 query / query 全是过滤域外的空词 / size 语法错
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("size:abc")}}, &r));
        QVERIFY(r.isError);
        // 无快照：明确报错（提示先开主程序建索引），不静默空成功
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("hello")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(r.payload.value(QStringLiteral("error")).toString()
                    .contains(QStringLiteral("索引")));
        // 伪造『不存在卷 @』的快照：卷不可访问走 stale 返回 + notes 提示
        const QString idxDir = dataDir.path() + QStringLiteral("/search-index");
        QVERIFY(QDir().mkpath(idxDir));
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(50, 5, QStringLiteral("hello.txt"), 0, 12);
        QVERIFY(idx.save(idxDir + QStringLiteral("/@.idx"), QChar('@'), 1, 2, 3));
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("hello")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("returned")).toDouble(), 1.0);
        QCOMPARE(r.payload.value(QStringLiteral("results")).toArray()
                     .at(0).toObject().value(QStringLiteral("path")).toString(),
                 QStringLiteral("@:/hello.txt"));
        QVERIFY(!r.payload.value(QStringLiteral("notes")).toArray().isEmpty());
    }

    // ---- T-097：热键设置存取（默认值/往返/非法回退，注入式独立实例） ----
    void hotkey_settings_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.path() + QStringLiteral("/hotkey.ini"));
        // 默认值五键齐（capture F1 / pin F3 / 划词 Ctrl+T /
        // dsh Ctrl+G / search Ctrl+Q）
        QCOMPARE(s.captureHotKeyVk(), 0x70u);
        QCOMPARE(s.captureHotKeyModifiers(), 0u);
        QCOMPARE(s.pinHotKeyVk(), 0x72u);
        QCOMPARE(s.pinHotKeyModifiers(), 0u);
        QCOMPARE(s.selectionTranslateHotKeyVk(), 0x54u);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), 0x0002u);
        QCOMPARE(s.dshHotKeyVk(), 0x47u);
        QCOMPARE(s.dshHotKeyModifiers(), 0x0002u);
        QCOMPARE(s.searchHotKeyVk(), 0x51u);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        // 往返
        s.setPinHotKey(0x42, 0x0003);
        QCOMPARE(s.pinHotKeyVk(), 0x42u);
        QCOMPARE(s.pinHotKeyModifiers(), 0x0003u);
        s.setSearchHotKey(0x52, 0x0002);
        QCOMPARE(s.searchHotKeyVk(), 0x52u);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        s.setCaptureHotKeyModifiers(0x0001);
        QCOMPARE(s.captureHotKeyModifiers(), 0x0001u);
        // 修饰键合法性（validHotkeyModifiers：非 0 且低 4 位之外无未知位）：
        // 0 与含未知位都回退默认——防手改 ini 写出全局吞键的裸字母
        s.setSearchHotKey(0x52, 0);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        s.setDshHotKey(0x48, 0x00FF);
        QCOMPARE(s.dshHotKeyModifiers(), 0x0002u);
        // vk 越界回退默认
        s.setPinHotKey(0x00FF, 0);
        QCOMPARE(s.pinHotKeyVk(), 0x72u);
    }

    // ============================================================
    // /optimize 批 1：测试保护网（USN 解析纯函数 / 查询与路径口径 /
    // 热键矩阵 / 托管任务升级 / 调度顺序 / 主题 token 完整性）
    // ============================================================

    // 守护 parseRecord 双布局解析：V4 形与经典 V2 的字段抽取、FRN 低 48 位
    // 掩码、end 紧贴缓冲尾边界，以及全部拒绝分支
    void usn_parse_record_layouts()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };

        // V4 形（FileNameOffset@58 == 60）：rl=80，名字恰好顶到缓冲尾
        std::vector<quint8> v4(80, 0);
        putU32(v4.data(), 80);                        // RecordLength@0
        putU64(v4.data() + 8, 0xABC1000000000065ULL); // FRN@8（高 16 位序号非零）
        putU64(v4.data() + 16, 0x0005000000000005ULL); // parent@16（低 48 位=5）
        putU32(v4.data() + 40, 0x00000100);           // reason@40（FileCreate）
        putU32(v4.data() + 52, 0x20);                 // attrs@52
        putU16(v4.data() + 56, 20);                   // nameLen@56（字节数）
        putU16(v4.data() + 58, 60);                   // FileNameOffset@58 == 60 → V4
        memcpy(v4.data() + 60, L"report.txt", 20);    // name@60
        usn_detail::ParsedRecord r;
        // end 恰好等于 p+rl：紧贴缓冲尾的正常记录
        QVERIFY(usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        QCOMPARE(r.frn, quint64(0x65)); // 低 48 位掩码后 = 101
        QCOMPARE(r.parent, quint64(5));
        QCOMPARE(r.reason, quint32(0x00000100));
        QCOMPARE(r.attrs, quint32(0x20));
        QCOMPARE(r.nameLen, 10);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen),
                 QStringLiteral("report.txt"));

        // 经典 V2（FRN@12/parent@20/reason@44/attrs@56/nameLen@60/nameOff@62）
        std::vector<quint8> v2(74, 0);
        putU32(v2.data(), 74);
        putU64(v2.data() + 12, 0x7FFF0000000000C8ULL); // FRN@12（低 48 位=200）
        putU64(v2.data() + 20, 0x0001000000000064ULL); // parent@20（低 48 位=100）
        putU32(v2.data() + 44, 0x00002000);            // reason@44（RenameNewName）
        putU32(v2.data() + 56, 0x10);                  // attrs@56（目录）
        putU16(v2.data() + 60, 10);                    // nameLen@60（字节数）
        putU16(v2.data() + 62, 64);                    // nameOff@62
        memcpy(v2.data() + 64, L"notes", 10);          // name@nameOff
        QVERIFY(usn_detail::parseRecord(v2.data(), v2.data() + v2.size(), r));
        QCOMPARE(r.frn, quint64(0xC8));
        QCOMPARE(r.parent, quint64(0x64));
        QCOMPARE(r.reason, quint32(0x00002000));
        QCOMPARE(r.attrs, quint32(0x10));
        QCOMPARE(r.nameLen, 5);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen), QStringLiteral("notes"));

        // 拒绝：缓冲不足 60 字节
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + 59, r));
        // 拒绝：rl < 60
        putU32(v4.data(), 59);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        // 拒绝：p + rl 越过 end
        putU32(v4.data(), 200);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        putU32(v4.data(), 80); // 恢复
        // 拒绝：nameLen == 0
        putU16(v4.data() + 56, 0);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        // 拒绝：名字越出记录长度（60 + 24 > 80）
        putU16(v4.data() + 56, 24);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
    }

    // 守护 applyUsaFixups：USA 校验值换回真实数据的原地修复与全部拒绝分支
    void usn_apply_usa_fixups()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto tailU16 = [](std::vector<quint8> &rec, quint32 off) {
            quint16 v = 0;
            memcpy(&v, rec.data() + off, 2);
            return v;
        };
        // 1024 字节 = 2 扇区：usaOffset=0x30、usaCount=3、USA=[3,0xAAAA,0xBBBB]，
        // 两扇区尾（偏移 510/1022）预置 USA[0]=3
        auto makeRec = [&putU16](quint16 tail0, quint16 tail1) {
            std::vector<quint8> rec(1024, 0);
            memcpy(rec.data(), "FILE", 4);      // 签名 'FILE'
            putU16(rec.data() + 4, 0x30);       // usaOffset@4
            putU16(rec.data() + 6, 3);          // usaCount@6
            putU16(rec.data() + 0x30, 3);       // USA[0] 校验值
            putU16(rec.data() + 0x32, 0xAAAA);  // USA[1] → 扇区 1 真值
            putU16(rec.data() + 0x34, 0xBBBB);  // USA[2] → 扇区 2 真值
            putU16(rec.data() + 510, tail0);
            putU16(rec.data() + 1022, tail1);
            return rec;
        };

        auto rec = makeRec(3, 3);
        QVERIFY(usn_detail::applyUsaFixups(rec.data(), quint32(rec.size())));
        QCOMPARE(tailU16(rec, 510), quint16(0xAAAA)); // 扇区尾换回真实数据
        QCOMPARE(tailU16(rec, 1022), quint16(0xBBBB));

        // 拒绝：签名错
        auto bad = makeRec(3, 3);
        memcpy(bad.data(), "FILO", 4);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：usaOffset < 48
        bad = makeRec(3, 3);
        putU16(bad.data() + 4, 32);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：usaCount 与 recLen/512 不符（1024 字节需 3）
        bad = makeRec(3, 3);
        putU16(bad.data() + 6, 2);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：扇区尾陈旧（≠USA[0]）
        bad = makeRec(4, 3);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
    }

    // 守护 parseDataRuns：多 run 解析（长度字段 1–2 字节、负偏移单字节
    // 0xFF 符号扩展为 -1 使 LCN 递减）与全部拒绝分支
    void usn_parse_data_runs()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        // 属性缓冲 64 字节：偏移 0x20 处放 u16 runlist 偏移，其后跟 runlist
        //（runlist 起点取 0x24，避开 0x20-0x21 的偏移字段本身）
        auto makeAttr = [&putU16](quint16 runListOffset) {
            std::vector<quint8> attr(64, 0);
            putU16(attr.data() + 0x20, runListOffset);
            return attr;
        };

        // 两个 run：[1,1]=+5 簇@LCN2；[2,1]=256 簇、偏移单字节 0xFF → 符号
        // 扩展为 -1 → LCN 递减到 1
        auto attr = makeAttr(0x24);
        attr[0x24] = 0x11;          // 头字节：lenBytes=1, offBytes=1
        attr[0x25] = 5;             // clusters
        attr[0x26] = 2;             // delta +2
        attr[0x27] = 0x12;          // 头字节：lenBytes=2, offBytes=1
        attr[0x28] = 0x00;
        attr[0x29] = 0x01;          // clusters = 0x0100 = 256
        attr[0x2A] = quint8(0xFF);  // delta = -1（符号扩展）
        std::vector<usn_detail::DataRun> runs;
        QVERIFY(usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        QCOMPARE(runs.size(), qsizetype(2));
        QCOMPARE(runs[0].lcn, quint64(2));
        QCOMPARE(runs[0].clusters, quint64(5));
        QCOMPARE(runs[1].lcn, quint64(1)); // 2 + (-1)：负偏移递减
        QCOMPARE(runs[1].clusters, quint64(256));

        // 拒绝：runlist 偏移为 0
        attr = makeAttr(0);
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：偏移 ≥ attrLen
        attr = makeAttr(64);
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：lenBytes == 0（头字节 0x10）
        attr = makeAttr(0x24);
        attr[0x24] = 0x10;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：lenBytes > 8（头字节 0x09）
        attr = makeAttr(0x24);
        attr[0x24] = 0x09;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：runlist 截断（p + lenBytes + offBytes > attr 末尾）
        attr = makeAttr(62);
        attr[62] = 0x24; // lenBytes=4, offBytes=2，但只剩 1 字节
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：空 runlist（首字节 0 = 终止符）
        attr = makeAttr(0x24);
        attr[0x24] = 0;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
    }

    // 守护 harvestRecordNames：$FILE_NAME 提取（parent 低 48 位/isDir 按
    // flagsFn & 0x10000000/realSize/名字）、DOS 8.3 别名跳过与拒绝分支
    void usn_harvest_record_names()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };
        // 常驻 $FILE_NAME 属性（type 0x30、无属性名）：返回 8 对齐属性长度
        auto putFileNameAttr = [&](std::vector<quint8> &rec, quint32 off,
                                   quint64 parentRaw, quint32 flagsFn,
                                   quint64 realSize, const wchar_t *name,
                                   quint8 nsId) {
            const quint32 nameChars = quint32(wcslen(name));
            const quint32 valueOff = 0x18; // 常驻属性头 24 字节后即值
            const quint32 valueLen = 66 + nameChars * 2; // 结构 66 字节 + 名字
            const quint32 attrLen = (valueOff + valueLen + 7) & ~7u;
            putU32(rec.data() + off, 0x30);            // type = $FILE_NAME
            putU32(rec.data() + off + 4, attrLen);     // length
            rec[off + 8] = 0;                          // nonResident = 常驻
            rec[off + 9] = 0;                          // nameLength = 无属性名
            putU32(rec.data() + off + 0x10, valueLen); // valueLength
            putU16(rec.data() + off + 0x14, quint16(valueOff)); // valueOffset
            quint8 *fn = rec.data() + off + valueOff;
            putU64(fn, parentRaw);      // parentFrn
            putU64(fn + 48, realSize);  // realSize（times/allocatedSize 留 0）
            putU32(fn + 56, flagsFn);   // flagsFn：0x10000000 = 目录
            fn[64] = quint8(nameChars); // nameLength（字符数）
            fn[65] = nsId;              // namespaceId：2 = DOS 8.3
            for (quint32 i = 0; i < nameChars; ++i) // WCHAR 名字紧随结构
                putU16(fn + 66 + i * 2, quint16(name[i]));
            return attrLen;
        };
        auto makeRec = [&](quint16 flags) {
            std::vector<quint8> rec(176, 0);
            memcpy(rec.data(), "FILE", 4);
            putU16(rec.data() + 20, 32);    // firstAttributeOffset@20
            putU16(rec.data() + 22, flags); // flags@22：bit0 = in use
            const quint32 len = putFileNameAttr(rec, 32, 0x0007000000000064ULL,
                                                0x20, 1234, L"report.txt", 1);
            putU32(rec.data() + 32 + len, 0xFFFFFFFFu); // 属性终止符
            return rec;
        };

        // 正常记录：首个非 DOS 名被取出；parent 掩码/isDir/realSize 齐全
        auto rec = makeRec(1);
        usn_detail::Harvested hv;
        QVERIFY(usn_detail::harvestRecordNames(rec.data(), quint32(rec.size()), hv));
        QCOMPARE(hv.parent, quint64(0x64)); // 0x0007_0000_0000_0064 → 100
        QVERIFY(!hv.isDir);
        QCOMPARE(hv.realSize, quint64(1234));
        QCOMPARE(hv.nameLen, 10);
        QCOMPARE(QString::fromWCharArray(hv.name, hv.nameLen),
                 QStringLiteral("report.txt"));

        // DOS 8.3 别名（namespaceId==2）被跳过，取其后的 Win32 名
        {
            std::vector<quint8> dos(304, 0);
            memcpy(dos.data(), "FILE", 4);
            putU16(dos.data() + 20, 32);
            putU16(dos.data() + 22, 1);
            const quint32 len0 = putFileNameAttr(dos, 32, 5, 0x20, 0,
                                                 L"REPORT~1.TXT", 2);
            const quint32 len1 = putFileNameAttr(dos, 32 + len0, 5, 0x10000000,
                                                 0, L"Report.txt", 1);
            putU32(dos.data() + 32 + len0 + len1, 0xFFFFFFFFu);
            QVERIFY(usn_detail::harvestRecordNames(dos.data(), quint32(dos.size()), hv));
            QCOMPARE(QString::fromWCharArray(hv.name, hv.nameLen),
                     QStringLiteral("Report.txt"));
            QCOMPARE(hv.nameLen, 10);
            QCOMPARE(hv.parent, quint64(5));
            QVERIFY(hv.isDir); // flagsFn & 0x10000000 → 目录
        }

        // 拒绝：未使用记录（flags bit0 == 0，空闲/已删槽位）
        rec = makeRec(0);
        QVERIFY(!usn_detail::harvestRecordNames(rec.data(), quint32(rec.size()), hv));
        // 拒绝：无 $FILE_NAME，首个属性即终止符
        {
            std::vector<quint8> none(64, 0);
            memcpy(none.data(), "FILE", 4);
            putU16(none.data() + 20, 32);
            putU16(none.data() + 22, 1);
            putU32(none.data() + 32, 0xFFFFFFFFu);
            QVERIFY(!usn_detail::harvestRecordNames(none.data(), quint32(none.size()), hv));
        }
        // 拒绝：名字越出属性末尾（nameLength 虚大 → 名字边界检查失败）
        {
            std::vector<quint8> big(176, 0);
            memcpy(big.data(), "FILE", 4);
            putU16(big.data() + 20, 32);
            putU16(big.data() + 22, 1);
            putFileNameAttr(big, 32, 5, 0x20, 0, L"x", 1);
            big[32 + 0x18 + 64] = 200; // nameLength 字段（值头 +0x40）虚写 200 字符
            QVERIFY(!usn_detail::harvestRecordNames(big.data(), quint32(big.size()), hv));
        }
    }

    // 守护 wildcardMatch 经典通配符语义：精确串、* 吞多段带回溯、? 恰一
    // 字符、结尾连续 *；两侧须已折叠小写（口径见 SearchQuery.h）
    void search_wildcard_match()
    {
        // 精确串
        QVERIFY(wildcardMatch(u"report.txt", u"report.txt"));
        // * 吞多段（含跨点段）
        QVERIFY(wildcardMatch(u"notes.txt", u"*.txt"));
        QVERIFY(wildcardMatch(u"a.tar.bz2", u"a*bz2"));
        // ? 恰一字符：多了少了都不行
        QVERIFY(wildcardMatch(u"abc", u"a?c"));
        QVERIFY(!wildcardMatch(u"ac", u"a?c"));
        QVERIFY(!wildcardMatch(u"abbc", u"a?c"));
        // a*bc 回溯：失败后回退 * 重新吞段
        QVERIFY(wildcardMatch(u"abcbc", u"a*bc"));
        QVERIFY(!wildcardMatch(u"abcc", u"a*bc"));
        // 结尾连续 *（含匹配空尾）
        QVERIFY(wildcardMatch(u"abcdef", u"abc**"));
        QVERIFY(wildcardMatch(u"abc", u"abc*"));
        // 不匹配返回 false
        QVERIFY(!wildcardMatch(u"notes.txt", u"*.doc"));
        QVERIFY(!wildcardMatch(u"foo", u"bar"));
    }

    // 守护 FileIndex::pathFor 断链/循环父链的韧性：断点 "(?)" 占位不中断、
    // 循环链由深度护栏（128 层）终止且不丢失名字
    void file_index_path_for_broken_chain()
    {
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(300, 999, QStringLiteral("orphan.txt"), 0); // 父 999 不存在
        idx.upsert(301, 300, QStringLiteral("child.txt"), 0);  // 挂在断链条目下
        idx.upsert(200, 201, QStringLiteral("cycleA"), FileIndexEntry::kAttrDirectory);
        idx.upsert(201, 200, QStringLiteral("cycleB"), FileIndexEntry::kAttrDirectory); // A→B→A

        // 断链："(?)" 占位出现在断点，条目自身路径仍可返回
        QCOMPARE(idx.pathFor(idx.indexOfFrn(300), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/(?)/orphan.txt"));
        // 断链之下：占位之上仍能拼到断链条目自身名（实现口径：父链收集先于
        // 父项检查，断链条目名字保留在占位之后）
        QCOMPARE(idx.pathFor(idx.indexOfFrn(301), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/(?)/orphan.txt/child.txt"));

        // 循环父链：护栏兜底终止；占位 + 两个名字各出现 64 次（128 层）
        const QString cyc = idx.pathFor(idx.indexOfFrn(200), QStringLiteral("Q:/"));
        QVERIFY(cyc.contains(QStringLiteral("(?)")));
        QCOMPARE(cyc.count(QStringLiteral("cycleA")), qsizetype(64));
        QCOMPARE(cyc.count(QStringLiteral("cycleB")), qsizetype(64));
    }

    // 守护 parseSearchQuery size: 边界口径（运算符/单位/区间互换/引号带
    // 空格/过滤叠加/错误文案）；期望值全部按 SearchQuery.cpp 实现推导
    void search_query_size_edges()
    {
        SearchQuery q = parseSearchQuery(QStringLiteral("size:=5kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL); // = 为精确匹配（min=max）
        // 无运算符 = 同精确匹配
        q = parseSearchQuery(QStringLiteral("size:5kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL);
        // 单位带空格须引号包住（词法按空格切 token）
        q = parseSearchQuery(QStringLiteral("size:\"5 KB\""));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL);
        QVERIFY(q.nameTerms.isEmpty());
        // 不带引号的 "5 KB"：size:5（5 字节）+ "kb" 落成名词——token 口径如此
        q = parseSearchQuery(QStringLiteral("size:5 kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5LL);
        QCOMPARE(q.size.maxBytes, 5LL);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("kb")});
        // 区间与上下界互换自动纠正
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        q = parseSearchQuery(QStringLiteral("size:10mb..1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        // 各运算符
        q = parseSearchQuery(QStringLiteral("size:>=1k"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024LL);
        QCOMPARE(q.size.maxBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("size:<100"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.maxBytes, 99LL); // 严格小于
        QCOMPARE(q.size.minBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("size:<=2k"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.maxBytes, 2048LL);
        QCOMPARE(q.size.minBytes, -1LL);
        // 名词 AND + 过滤域叠加
        q = parseSearchQuery(QStringLiteral("report size:>10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("report")});
        QCOMPARE(q.size.minBytes, 10 * 1024 * 1024LL + 1); // 严格大于
        QCOMPARE(q.size.maxBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("path:docs ext:pdf size:>=1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("docs")});
        QCOMPARE(q.exts, QStringList{QStringLiteral("pdf")});
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);

        // 错误文案：空值 / 未知单位 / 运算符后无数字
        q = parseSearchQuery(QStringLiteral("size:"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("缺少")));
        q = parseSearchQuery(QStringLiteral("size:5xy"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("不认识")));
        q = parseSearchQuery(QStringLiteral("size:>"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("不认识")));
        // 三连点 `1mb...10mb`（多打一个点）：S6 收紧后按多点写法报错，不再
        // 宽容切分成 "1mb" + ".10mb" 那种 [0.1mb, 1mb] 错位区间
        q = parseSearchQuery(QStringLiteral("size:1mb...10mb"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("区间")));
    }

    // 守护五组全局热键的默认值/合法往返/非法回退矩阵（数据驱动循环，读侧
    // 校验口径见 Settings.cpp validHotkeyModifiers；setter 照写 INI、getter
    // 兜底，同一实例即可验证）
    void settings_hotkey_groups_matrix()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.path() + QStringLiteral("/x.ini"));

        struct Group
        {
            const char *name;
            quint32 defVk, defMod;
            std::function<quint32(const Settings &)> vk, mod;
            std::function<void(Settings &, quint32, quint32)> set;
        };
        const Group groups[] = {
            {"capture", 0x70, 0x0000,
             [](const Settings &s) { return s.captureHotKeyVk(); },
             [](const Settings &s) { return s.captureHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) {
                 s.setCaptureHotKeyVk(vk);
                 s.setCaptureHotKeyModifiers(mod);
             }},
            {"pin", 0x72, 0x0000,
             [](const Settings &s) { return s.pinHotKeyVk(); },
             [](const Settings &s) { return s.pinHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setPinHotKey(vk, mod); }},
            {"selectionTranslate", 0x54, 0x0002,
             [](const Settings &s) { return s.selectionTranslateHotKeyVk(); },
             [](const Settings &s) { return s.selectionTranslateHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) {
                 s.setSelectionTranslateHotKey(vk, mod);
             }},
            {"dsh", 0x47, 0x0002,
             [](const Settings &s) { return s.dshHotKeyVk(); },
             [](const Settings &s) { return s.dshHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setDshHotKey(vk, mod); }},
            {"search", 0x51, 0x0002,
             [](const Settings &s) { return s.searchHotKeyVk(); },
             [](const Settings &s) { return s.searchHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setSearchHotKey(vk, mod); }},
        };

        for (const Group &g : groups) {
            // 默认 vk 与默认修饰键
            QCOMPARE(g.vk(s), g.defVk);
            QCOMPARE(g.mod(s), g.defMod);
            // set 合法值后 get 回读一致
            g.set(s, 0x74 /* F5 */, 0x0005 /* ALT|SHIFT */);
            QCOMPARE(g.vk(s), quint32(0x74));
            QCOMPARE(g.mod(s), quint32(0x0005));
            // vk=0 与 vk=0xFF 越界 → 回退默认 vk（INI 照写，读侧兜底）
            g.set(s, 0, 0x0005);
            QCOMPARE(g.vk(s), g.defVk);
            QCOMPARE(g.mod(s), quint32(0x0005)); // 合法 mod 不受牵连
            g.set(s, 0xFF, 0x0005);
            QCOMPARE(g.vk(s), g.defVk);
            // mod=0x10（未知位）与 mod=0xFF → 回退默认 mod
            g.set(s, 0x74, 0x10);
            QCOMPARE(g.mod(s), g.defMod);
            g.set(s, 0x74, 0xFF);
            QCOMPARE(g.mod(s), g.defMod);
        }
    }

    // 守护 dueTodos 输入顺序稳定：同日两条提醒时间相同的代办按 JSONL 顺序
    // 返回；提前量恰等于上限 720 分钟时照常生效（提醒点恰等于 now 仍到期）
    void todo_scheduler_due_order_stable()
    {
        CalendarTaskStore store;
        QVERIFY(store.fromJson(QStringLiteral(
            "{\"2026-11-30\":["
            "{\"Text\":\"第一条\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"第二条\",\"Done\":false,\"Time\":\"10:00\"},"
            "{\"Text\":\"满提前量\",\"Done\":false,\"Time\":\"22:00\",\"Remind\":720}"
            "]}")));
        // now=10:00：前两条同时到期（提前 15 分钟）；第三条提醒点 22:00-720min
        // 恰为 10:00（宽限 12h 边界含，实现口径：secsTo(now) <= 12h 即提醒）
        const QVector<TodoDue> due = TodoScheduler::dueTodos(
            store, QDateTime(QDate(2026, 11, 30), QTime(10, 0)), 15);
        QCOMPARE(due.size(), qsizetype(3));
        // 同日多条保持 JSONL 顺序（同日内按下标顺序遍历）
        QCOMPARE(due.at(0).index, 0);
        QCOMPARE(due.at(0).text, QStringLiteral("第一条"));
        QCOMPARE(due.at(1).index, 1);
        QCOMPARE(due.at(1).text, QStringLiteral("第二条"));
        QCOMPARE(due.at(0).remindAt, due.at(1).remindAt); // 提醒时间相同
        QCOMPARE(due.at(2).index, 2);
        // 提前量恰等于上限：720 生效，remindAt 恰等于 now（到期边界含）
        QCOMPARE(due.at(2).remindMinutes, int(TodoScheduler::kMaxLeadMinutes));
        QCOMPARE(due.at(2).remindAt, QDateTime(QDate(2026, 11, 30), QTime(10, 0)));
    }

    // 守护日历主题 token 表完整性：每个注册 id × 明暗两套的全部颜色 token
    // 非空合法、id/标题自洽；无效 id（含旧档 id）回退 paper（2026-12-10
    // 四方向制，旧档手改 JSON 的兜底口径不变）
    void calendar_theme_tokens_complete()
    {
        // 全部颜色 token 成员指针表：逐成员 isValid 守住「非空且合法」
        const QList<QColor CalendarThemeTokens::*> colors = {
            &CalendarThemeTokens::panelTint,      &CalendarThemeTokens::panelSolid,
            &CalendarThemeTokens::textPrimary,    &CalendarThemeTokens::textSecondary,
            &CalendarThemeTokens::textWeekHeader, &CalendarThemeTokens::solarTerm,
            &CalendarThemeTokens::link,           &CalendarThemeTokens::linkHover,
            &CalendarThemeTokens::accentWarm,     &CalendarThemeTokens::accentBar,
            &CalendarThemeTokens::weekendDate,    &CalendarThemeTokens::weekendTint,
            &CalendarThemeTokens::gridLine,       &CalendarThemeTokens::pillBg,
            &CalendarThemeTokens::pillBorder,     &CalendarThemeTokens::pillText,
            &CalendarThemeTokens::todoWaiting,    &CalendarThemeTokens::todoDone,
            &CalendarThemeTokens::todoOver,
        };
        const QStringList ids = calendarThemeIds();
        QCOMPARE(ids.size(), 4); // paper / pine / gilt / dusk
        for (const QString &id : ids) {
            for (const bool dark : {false, true}) {
                const CalendarThemeTokens t = calendarThemeTokens(id, dark);
                QCOMPARE(t.id, id); // id 自洽
                QVERIFY(!t.title.isEmpty());
                QCOMPARE(t.title, calendarThemeTitle(id));
                QVERIFY(t.panelTintBaseAlpha > 0);
                for (const auto color : colors)
                    QVERIFY2((t.*color).isValid(),
                             qPrintable(QStringLiteral("主题 %1（%2）存在无效颜色 token")
                                            .arg(id, dark ? QStringLiteral("深")
                                                          : QStringLiteral("浅"))));
            }
        }
        // 无效 id 回退默认方向 paper
        const CalendarThemeTokens fallback =
            calendarThemeTokens(QStringLiteral("no-such"), true);
        QCOMPARE(fallback.id, QStringLiteral("paper"));
    }

    // ============================================================
    // /optimize 批 2：搜索引擎修复的保护用例（盘位对账 / V2 越界守卫 /
    // size 溢出与多点区间）
    // ============================================================

    // 守护盘位对账纯函数：在线卷保留索引与就绪态、noUsn 清旗借重扫重试、
    // 序列号刷新、消失卷丢弃、新卷空白追加、结果顺序随 found（不触盘不触 Win32）
    void search_engine_reconcile_volumes()
    {
        std::vector<search_detail::VolumeState> volumes;
        auto seed = [&volumes](QChar drive, bool ready, bool noUsn, quint64 serial) {
            search_detail::VolumeState v;
            v.drive = drive;
            v.rootPrefix = drive + QStringLiteral(":/");
            v.serial = serial;
            v.ready = ready;
            v.noUsn = noUsn;
            volumes.push_back(std::move(v));
        };

        // (a) 旧表 [C 就绪, D 不可索引]，found 同序：D 清旗重试、序列号刷新
        seed(QLatin1Char('C'), true, false, 1);
        seed(QLatin1Char('D'), false, true, 2);
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 1}, {QLatin1Char('D'), 2}});
        QCOMPARE(volumes.size(), size_t(2));
        QVERIFY(volumes[0].ready);
        QVERIFY(!volumes[0].noUsn);
        QVERIFY(!volumes[1].noUsn); // 上一轮判不可索引的卷借重扫重试
        QCOMPARE(volumes[1].serial, quint64(2));

        // (b) found 里没有 D：消失的卷被丢弃
        SearchEngine::reconcileVolumes(volumes, {{QLatin1Char('C'), 1}});
        QCOMPARE(volumes.size(), size_t(1));
        QCOMPARE(volumes[0].drive, QChar(QLatin1Char('C')));

        // (c) 新卷以空白状态追加在末尾
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 1}, {QLatin1Char('E'), 3}});
        QCOMPARE(volumes.size(), size_t(2));
        QCOMPARE(volumes[1].drive, QChar(QLatin1Char('E')));
        QCOMPARE(volumes[1].rootPrefix, QStringLiteral("E:/"));
        QVERIFY(!volumes[1].ready);
        QVERIFY(!volumes[1].noUsn);
        QCOMPARE(volumes[1].serial, quint64(3));

        // (d) 已就绪卷序列号变化（重格式化）：就绪态保持，序列号刷新——快照
        // 自然失配重建
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 99}, {QLatin1Char('E'), 3}});
        QCOMPARE(volumes.size(), size_t(2));
        QVERIFY(volumes[0].ready);
        QCOMPARE(volumes[0].serial, quint64(99));

        // (e) 结果顺序随 found：与旧表相反也照排，就绪态跟随卷本身
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('E'), 3}, {QLatin1Char('C'), 99}});
        QCOMPARE(volumes.size(), size_t(2));
        QCOMPARE(volumes[0].drive, QChar(QLatin1Char('E')));
        QCOMPARE(volumes[1].drive, QChar(QLatin1Char('C')));
        QVERIFY(volumes[1].ready);
    }

    // 守护经典 V2 分支的越界读守卫（S4）：记录长度不足 64 字节（nameLen/nameOff
    // 在 @60/@62）时拒绝而非读到缓冲尾之外；合法 V2 紧贴缓冲尾仍解析成功
    void usn_parse_record_truncated_v2_tail()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };
        usn_detail::ParsedRecord r;

        // rl == 60、缓冲恰 60 字节：旧实现会在 @60/@62 越界读缓冲尾
        std::vector<quint8> r60(60, 0);
        putU32(r60.data(), 60);     // RecordLength@0
        putU16(r60.data() + 58, 0); // FileNameOffset@58 != 60 → 走经典 V2 分支
        QVERIFY(!usn_detail::parseRecord(r60.data(), r60.data() + r60.size(), r));

        // rl == 62、缓冲恰 62 字节：同样不足 64
        std::vector<quint8> r62(62, 0);
        putU32(r62.data(), 62);
        putU16(r62.data() + 58, 0);
        QVERIFY(!usn_detail::parseRecord(r62.data(), r62.data() + r62.size(), r));

        // 合法 V2（rl = 64 + 2×名字字符数 = 70，名字 "abc"）紧贴缓冲尾
        std::vector<quint8> ok(70, 0);
        putU32(ok.data(), 70);
        putU64(ok.data() + 12, 0x1234);     // FRN@12
        putU64(ok.data() + 20, 0x5678);     // parent@20
        putU32(ok.data() + 44, 0x00000100); // reason@44（FileCreate）
        putU32(ok.data() + 56, 0x20);       // attrs@56
        putU16(ok.data() + 60, 6);          // nameLen@60（字节数）
        putU16(ok.data() + 62, 64);         // nameOff@62
        memcpy(ok.data() + 64, L"abc", 6);  // name@64
        QVERIFY(usn_detail::parseRecord(ok.data(), ok.data() + ok.size(), r));
        QCOMPARE(r.frn, quint64(0x1234));
        QCOMPARE(r.parent, quint64(0x5678));
        QCOMPARE(r.reason, quint32(0x00000100));
        QCOMPARE(r.attrs, quint32(0x20));
        QCOMPARE(r.nameLen, 3);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen), QStringLiteral("abc"));
    }

    // 守护 size: 解析的溢出守卫（S5）与多点区间报错（S6）：边界内可表示、
    // 边界上拒绝、天文数字拒绝（改前是 UB）；多打一个点报错而非静默错位
    void search_query_size_overflow_and_range_typos()
    {
        // 8388607tb = (2^23−1)×2^40 = 2^63−2^40：double 精确表示、qint64 可容，
        // 严格大于后 +1 恰卡在可表示上界
        SearchQuery q = parseSearchQuery(QStringLiteral("size:>8388607tb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 9223370937343148033LL);
        // 8388608tb = 2^63：double→qint64 窄化会越界（UB），守卫拒绝
        q = parseSearchQuery(QStringLiteral("size:>8388608tb"));
        QVERIFY(!q.ok);
        // 天文数字：乘出单位远超 2^63（inf/nan 同被 !(x<y) 挡住）
        q = parseSearchQuery(QStringLiteral("size:>99999999999999999999tb"));
        QVERIFY(!q.ok);
        // 多打一个点：旧实现静默解析成错位区间 [0.1mb, 1mb]，现报错
        q = parseSearchQuery(QStringLiteral("size:1mb...10mb"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("区间")));
        // 正常两点区间不受影响
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
    }

    // 守护 CalendarSettings 坏档自愈（与 calendar_task_store_corrupt_file_bad_evidence
    // 同法）：save 改走 QSaveFile 原子写后，settings.json 解析失败不再静默
    // 回默认——原档改名 .bad 留证后空载；后续 save 新档合法且不删旧证
    void calendar_settings_corrupt_file_bad_evidence()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        // 正常 save：合法档可 load 往返，且无 .bad 残留
        {
            CalendarSettings s;
            s.x = 100;
            s.appearanceOpacity = 60;
            s.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.x, 100);
            QCOMPARE(back.appearanceOpacity, 60);
            QVERIFY(!QFileInfo::exists(CalendarSettings::settingsPath()
                                       + QStringLiteral(".bad")));
        }
        // 覆写成坏 JSON：load 返回默认值，.bad 留证且内容 = 坏档原文
        const QString badJson = QStringLiteral("{ broken");
        {
            QFile bad(CalendarSettings::settingsPath());
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            bad.write(badJson.toUtf8());
            bad.close();
            const CalendarSettings recovered = CalendarSettings::load();
            QCOMPARE(recovered.x, 640); // 默认几何
            QCOMPARE(recovered.appearanceOpacity, 100); // 默认透明度
            QCOMPARE(recovered.appearanceTheme, QStringLiteral("paper")); // 默认主题
            const QString badPath =
                CalendarSettings::settingsPath() + QStringLiteral(".bad");
            QVERIFY(QFileInfo::exists(badPath));
            QFile evidence(badPath);
            QVERIFY(evidence.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(evidence.readAll()), badJson);
        }
        // 留证后再 save：新档合法可 load，.bad 仍在（不删证）
        {
            CalendarSettings s;
            s.x = 200;
            s.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.x, 200);
            QVERIFY(QFileInfo::exists(CalendarSettings::settingsPath()
                                      + QStringLiteral(".bad")));
        }
        CalendarSettings::setDataDirOverride(QString());
    }

    // ---- 批 5（/optimize #2 M1）：截图临时目录保留上限 ----
    void mcp_capture_screenshot_prune()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 12 张 png（13 位递增毫秒戳，与 runCaptureScreenshot 命名同口径）
        // + 1 张同前缀不同后缀 jpg + 1 张完全无关 png
        const qint64 baseMs = QDateTime::currentMSecsSinceEpoch();
        const QString pngName = QStringLiteral("goodybox_mcp_capture_%1.png");
        const QString jpgName = QStringLiteral("goodybox_mcp_capture_%1.jpg");
        for (int i = 0; i < 12; ++i) {
            QFile f(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + i, 13, 10, QLatin1Char('0')));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("png");
        }
        const QString jpgPath = dir.path() + QLatin1Char('/') + jpgName.arg(baseMs, 13, 10, QLatin1Char('0'));
        QFile jpg(jpgPath);
        QVERIFY(jpg.open(QIODevice::WriteOnly));
        jpg.write("jpg");
        const QString otherPath = dir.path() + QStringLiteral("/unrelated.png");
        QFile other(otherPath);
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("png");

        // 12 保留 10 → 删最旧 2 张，返回 2
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 10), 2);
        const QStringList left = QDir(dir.path())
                                     .entryList(QStringList{QStringLiteral("goodybox_mcp_capture_*.png")},
                                                QDir::Files);
        QCOMPARE(left.size(), 10);
        // 最旧两张（baseMs / baseMs+1）已删，最新一张（baseMs+11）还在
        QVERIFY(!QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs, 13, 10, QLatin1Char('0'))));
        QVERIFY(!QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + 1, 13, 10, QLatin1Char('0'))));
        QVERIFY(QFileInfo::exists(dir.path() + QLatin1Char('/') + pngName.arg(baseMs + 11, 13, 10, QLatin1Char('0'))));
        // 后缀不同 / 不同前缀：零误伤
        QVERIFY(QFileInfo::exists(jpgPath));
        QVERIFY(QFileInfo::exists(otherPath));

        // 10 保留 3 → 删 7 张
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 3), 7);
        QCOMPARE(QDir(dir.path())
                     .entryList(QStringList{QStringLiteral("goodybox_mcp_capture_*.png")}, QDir::Files)
                     .size(),
                 3);
        // 无超额（数量 ≤ keep）→ 删 0 张
        QCOMPARE(goodybox::pruneMcpCaptureTempPngs(dir.path(), 10), 0);
    }

    // ---- 批 5（/optimize #2 M2）：T-103 外观字段进 MCP 读写面 ----
    void mcp_domain_calendar_appearance()
    {
        // 数据目录重定向到临时目录，绝不写真实用户数据
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        // 写路径：合法主题 gilt + 越界不透明度 150 → 落 gilt、钳制 100
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"appearance_theme", QStringLiteral("gilt")},
                            {"appearance_opacity", 150}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_theme")).toString(),
                 QStringLiteral("gilt"));
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_opacity")).toDouble(),
                 100.0);
        // 持久化一致：绕过 MCP 直读设置档
        {
            const CalendarSettings persisted = CalendarSettings::load();
            QCOMPARE(persisted.appearanceTheme, QStringLiteral("gilt"));
            QCOMPARE(persisted.appearanceOpacity, 100);
        }
        // 非法主题：主题不变（合法值全集外整段忽略），note 说明「无效已忽略」
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_set"),
                QJsonObject{{"appearance_theme", QStringLiteral("nope")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("settings")).toObject()
                     .value(QStringLiteral("appearance_theme")).toString(),
                 QStringLiteral("gilt"));
        QVERIFY(r.payload.value(QStringLiteral("note")).toString()
                    .contains(QStringLiteral("无效已忽略")));
        {
            const CalendarSettings persisted = CalendarSettings::load();
            QCOMPARE(persisted.appearanceTheme, QStringLiteral("gilt"));
        }
        // 读路径：settings 含外观两键
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_calendar_settings_get"), QJsonObject{}, &r));
        QVERIFY(!r.isError);
        const QJsonObject settings = r.payload.value(QStringLiteral("settings")).toObject();
        QVERIFY(settings.contains(QStringLiteral("appearance_theme")));
        QVERIFY(settings.contains(QStringLiteral("appearance_opacity")));
        CalendarSettings::setDataDirOverride(QString());
    }

    // ---- 批 5（/optimize #2 M3）：协议帧处理纯函数逐分支矩阵 ----
    void mcp_protocol_frame_matrix()
    {
        // stub onCall：记录 name/args，回固定 payload，isError 可切换
        QStringList seenNames;
        QList<QJsonObject> seenArgs;
        bool stubIsError = false;
        const std::function<QJsonObject(const QString &, const QJsonObject &, bool *)> stub =
            [&](const QString &name, const QJsonObject &args, bool *isError) {
                seenNames << name;
                seenArgs << args;
                *isError = stubIsError;
                return QJsonObject{{"ok", true}};
            };
        QJsonArray fakeTools;
        fakeTools.append(QJsonObject{{"name", QStringLiteral("t1")}});
        fakeTools.append(QJsonObject{{"name", QStringLiteral("t2")}});

        // 每条应答原文：单行（不含 '\n'）且带 "jsonrpc":"2.0" 信封
        const auto checkEnvelope = [](const QByteArray &out) -> bool {
            return !out.contains('\n') && out.contains("\"jsonrpc\":\"2.0\"");
        };

        QByteArray out;
        // 1) initialize 无版本 → 缺省 2025-06-18 + serverInfo goodybox
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\","
                           "\"params\":{}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("id")).toDouble(), 1.0);
            QCOMPARE(resp.value(QStringLiteral("result")).toObject()
                         .value(QStringLiteral("protocolVersion")).toString(),
                     QStringLiteral("2025-06-18"));
            QCOMPARE(resp.value(QStringLiteral("result")).toObject()
                         .value(QStringLiteral("serverInfo")).toObject()
                         .value(QStringLiteral("name")).toString(),
                     QStringLiteral("goodybox"));
            QVERIFY(resp.value(QStringLiteral("result")).toObject()
                        .value(QStringLiteral("capabilities")).toObject()
                        .contains(QStringLiteral("tools")));
        }
        // 2) initialize 带版本 → 原样回显
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"initialize\","
                           "\"params\":{\"protocolVersion\":\"1999-01-01\"}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("protocolVersion")).toString(),
                 QStringLiteral("1999-01-01"));
        // 3) ping → result 为空对象
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonValue rv = QJsonDocument::fromJson(out).object()
                                      .value(QStringLiteral("result"));
            QCOMPARE(rv.isObject(), true);
            QVERIFY(rv.toObject().isEmpty());
        }
        // 4) notifications/initialized（通知）→ 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}"),
            fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        // 5) tools/list → 工具全集原样回传（2 项假数组）
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/list\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("tools")).toArray().size(),
                 2);
        // 6) tools/call → content[0] text 为 stub payload 的 compact 单行
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
                           "\"params\":{\"name\":\"goodybox_demo\",\"arguments\":"
                           "{\"k\":\"v\"}}}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject result = QJsonDocument::fromJson(out).object()
                                           .value(QStringLiteral("result")).toObject();
            QCOMPARE(result.value(QStringLiteral("isError")).toBool(), false);
            const QJsonObject block = result.value(QStringLiteral("content")).toArray()
                                          .at(0).toObject();
            QCOMPARE(block.value(QStringLiteral("type")).toString(), QStringLiteral("text"));
            // 花括号初始化的 QJsonObject 内含裸逗号，进 QCOMPARE 宏会被预处理
            // 拆参（C4002 连锁 C1075），先落局部量再比较
            const QJsonObject stubPayload{{"ok", true}};
            QCOMPARE(QJsonDocument::fromJson(
                         block.value(QStringLiteral("text")).toString().toUtf8()).object(),
                     stubPayload);
            // stub 确实收到 name/args
            QCOMPARE(seenNames.last(), QStringLiteral("goodybox_demo"));
            const QJsonObject stubArgs{{"k", QStringLiteral("v")}};
            QCOMPARE(seenArgs.last(), stubArgs);
        }
        // 7) tools/call isError → result.isError=true 透传
        stubIsError = true;
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
                           "\"params\":{\"name\":\"goodybox_demo\",\"arguments\":{}}}"),
            fakeTools, stub, &out));
        stubIsError = false;
        QVERIFY(checkEnvelope(out));
        QCOMPARE(QJsonDocument::fromJson(out).object()
                     .value(QStringLiteral("result")).toObject()
                     .value(QStringLiteral("isError")).toBool(),
                 true);
        // 8) 坏 JSON（非空行）→ -32700 且 id 为 null
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{ broken"), fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("error")).toObject()
                         .value(QStringLiteral("code")).toDouble(),
                     -32700.0);
            QVERIFY(resp.value(QStringLiteral("id")).isNull());
        }
        // 9) 未知方法带 id=7 → -32601 且 id==7
        QVERIFY(goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"bogus/method\"}"),
            fakeTools, stub, &out));
        QVERIFY(checkEnvelope(out));
        {
            const QJsonObject resp = QJsonDocument::fromJson(out).object();
            QCOMPARE(resp.value(QStringLiteral("error")).toObject()
                         .value(QStringLiteral("code")).toDouble(),
                     -32601.0);
            QCOMPARE(resp.value(QStringLiteral("id")).toDouble(), 7.0);
        }
        // 10) 未知方法无 id（通知）→ 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(
            QStringLiteral("{\"jsonrpc\":\"2.0\",\"method\":\"bogus/notify\"}"),
            fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        // 11) 空行/纯空白 → 无应答
        out.clear();
        QVERIFY(!goodybox::mcpHandleFrame(QStringLiteral("   \t"), fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
        QVERIFY(!goodybox::mcpHandleFrame(QString(), fakeTools, stub, &out));
        QVERIFY(out.isEmpty());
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

    // ---- T2 翻译响应正文提取（Translator::extractContent，双协议） ----
    void translator_extract_content()
    {
        // OpenAI 兼容：choices[0].message.content 命中
        QCOMPARE(goodybox::Translator::extractContent(
                     ApiFormat::OpenAI,
                     QStringLiteral("{\"choices\":[{\"message\":{\"role\":\"assistant\","
                                    "\"content\":\"hello world\"}}]}").toUtf8()),
                 QStringLiteral("hello world"));
        // 缺 choices → 空串（调用方按「API 返回空结果」处理——口径不变）
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"error\":{\"message\":\"boom\"}}").toUtf8()).isEmpty());
        // choices 空数组 / content 非字符串（对象形态）→ 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"choices\":[]}").toUtf8()).isEmpty());
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"choices\":[{\"message\":{\"content\":{\"a\":1}}}]}")
                        .toUtf8()).isEmpty());
        // 非法报文 → 空串（正常路径由调用方先行解析报「响应解析失败」，此处锁兜底口径）
        QVERIFY(goodybox::Translator::extractContent(ApiFormat::OpenAI, QByteArray("not json"))
                    .isEmpty());

        // Anthropic：content[] 混合块只拼 type=="text"（thinking 块忽略、顺序拼接）
        QCOMPARE(goodybox::Translator::extractContent(
                     ApiFormat::Anthropic,
                     QStringLiteral("{\"content\":["
                                    "{\"type\":\"thinking\",\"thinking\":\"暗自琢磨\"},"
                                    "{\"type\":\"text\",\"text\":\"part1\"},"
                                    "{\"type\":\"text\",\"text\":\"part2\"}]}").toUtf8()),
                 QStringLiteral("part1part2"));
        // 缺 content → 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::Anthropic,
                    QStringLiteral("{\"role\":\"assistant\",\"stop_reason\":\"end_turn\"}")
                        .toUtf8()).isEmpty());
        // content 为字符串（结构不符，块数组口径）→ 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::Anthropic,
                    QStringLiteral("{\"content\":\"plain\"}").toUtf8()).isEmpty());
    }

    // ---- T3 划词轮询决策（SelectionTranslator::decidePoll，全判定值矩阵） ----
    void selection_translator_poll_decision()
    {
        using ST = goodybox::SelectionTranslator;
        // 超时最先判定：拍数达上限（25）不看其余输入；边界恰等 25 → 超时、24 → 不超时
        QCOMPARE(ST::decidePoll(25, false, false), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(25, true, false), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(30, true, true), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(24, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(24, true, false), ST::PollDecision::Finish);
        QCOMPARE(ST::decidePoll(24, false, false), ST::PollDecision::Continue);

        // 序列号未变化：第 6 拍（≈600ms）重发 Ctrl+C、其余拍继续等
        //（重发分支 textEmpty 不参与决策，两值同验）
        QCOMPARE(ST::decidePoll(6, false, true), ST::PollDecision::Resend);
        QCOMPARE(ST::decidePoll(6, false, false), ST::PollDecision::Resend);
        QCOMPARE(ST::decidePoll(5, false, false), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(7, false, false), ST::PollDecision::Continue);

        // 序列号已变化：空文本（图片/清空）继续等、有文本完成
        QCOMPARE(ST::decidePoll(1, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(3, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(1, true, false), ST::PollDecision::Finish);
    }

    // ---- T4 图标 alpha 兜底（IconService::normalizeIconAlpha） ----
    void icon_service_normalize_alpha()
    {
        // 全图 alpha=0（透明通道缺失的老图标）：整体不透明化——逐像素核对
        // alpha==255 且 RGB 原样（qRgb 即 alpha=FF 的同 RGB 值）
        QImage allZero(2, 2, QImage::Format_ARGB32);
        allZero.setPixel(0, 0, qRgba(10, 20, 30, 0));
        allZero.setPixel(1, 0, qRgba(40, 50, 60, 0));
        allZero.setPixel(0, 1, qRgba(70, 80, 90, 0));
        allZero.setPixel(1, 1, qRgba(100, 110, 120, 0));
        goodybox::IconService::normalizeIconAlpha(allZero);
        QCOMPARE(allZero.pixel(0, 0), qRgb(10, 20, 30));
        QCOMPARE(allZero.pixel(1, 0), qRgb(40, 50, 60));
        QCOMPARE(allZero.pixel(0, 1), qRgb(70, 80, 90));
        QCOMPARE(allZero.pixel(1, 1), qRgb(100, 110, 120));

        // 任一像素 alpha>0：整图原样保留（真半透明语义不动，含全零像素）
        QImage mixed(2, 2, QImage::Format_ARGB32);
        mixed.setPixel(0, 0, qRgba(1, 2, 3, 0));
        mixed.setPixel(1, 0, qRgba(4, 5, 6, 0));
        mixed.setPixel(0, 1, qRgba(7, 8, 9, 200));
        mixed.setPixel(1, 1, qRgba(250, 251, 252, 255));
        const QImage mixedBefore = mixed.copy();
        goodybox::IconService::normalizeIconAlpha(mixed);
        QCOMPARE(mixed, mixedBefore);

        // 全不透明图：同样原样保留
        QImage opaque(1, 1, QImage::Format_ARGB32);
        opaque.setPixel(0, 0, qRgb(9, 9, 9));
        const QImage opaqueBefore = opaque.copy();
        goodybox::IconService::normalizeIconAlpha(opaque);
        QCOMPARE(opaque, opaqueBefore);

        // 空图：无像素可扫，安全 no-op
        QImage nullImg;
        goodybox::IconService::normalizeIconAlpha(nullImg);
        QVERIFY(nullImg.isNull());
    }

    // ---- agent 收件表纯函数（T-108 M2，core/agentharness）----
    void agentHarnessInboxRoundtrip()
    {
        using namespace goodybox::agentharness;
        InboxDocument doc;
        AgentEvent e;
        e.id = QStringLiteral("evt-1");
        e.source = QStringLiteral("manual");
        e.text = QStringLiteral("检查日历");
        e.createdAtMs = 1234;
        e.status = QStringLiteral("pending");
        e.tries = 1;
        e.nextAttemptMs = 60'000;
        e.lastError = QStringLiteral("超时");
        doc.events.append(e);
        doc.bookmarks.insert(QStringLiteral("download"), 999);

        const InboxDocument back = InboxDocument::fromJson(doc.toJson());
        QCOMPARE(back.version, 1);
        QCOMPARE(back.events.size(), 1);
        QCOMPARE(back.events[0].id, e.id);
        QCOMPARE(back.events[0].text, e.text);
        QCOMPARE(back.events[0].tries, 1);
        QCOMPARE(back.events[0].nextAttemptMs, qint64(60'000));
        QCOMPARE(back.events[0].lastError, e.lastError);
        QCOMPARE(back.bookmarks.value(QStringLiteral("download")), qint64(999));

        // 坏 JSON：空版不抛（盘上坏档的 .bad 留证在 loadInboxDocument，见下）
        const InboxDocument bad = InboxDocument::fromJson(QByteArray("not-json"));
        QVERIFY(bad.events.isEmpty());
        // 无 id 残条丢弃
        const InboxDocument partial = InboxDocument::fromJson(
            QByteArrayLiteral("{\"version\":1,\"events\":[{\"source\":\"manual\"}]}"));
        QVERIFY(partial.events.isEmpty());
    }

    void agentHarnessInboxBadDocEvidence()
    {
        // R5-02：坏 inbox.json 改名 .bad 留证后空载——此前坏档原地不动，任一
        // persist（含 shutdown）都会用空档把它无证覆写掉。目录注入临时目录，
        // 绝不触碰真实 agentDataDir（CalendarTaskStore 坏档自愈同法）；
        // 三场景各自独立临时目录（.bad 按先例「留证后不删」，跨场景会串扰）
        using namespace goodybox::agentharness;

        // 场景①：坏 JSON 档 → .bad 留证 + 空档返回
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            // 前置：文件缺失（首次使用）空载，不留 .bad
            bool badRenamed = true;
            const InboxDocument missing = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(missing.events.isEmpty());
            QVERIFY(!badRenamed);
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
            // 坏档：留证改名，证 = 原文
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{ broken json !!");
            f.close();
            badRenamed = false;
            const InboxDocument recovered = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(recovered.events.isEmpty());
            QVERIFY(recovered.bookmarks.isEmpty());
            QVERIFY(badRenamed);
            QVERIFY(!QFileInfo::exists(path)); // 原档已改名，后续 persist 不再覆写它
            QFile evidence(path + QStringLiteral(".bad"));
            QVERIFY(evidence.open(QIODevice::ReadOnly));
            QCOMPARE(evidence.readAll(), QByteArray("{ broken json !!"));
            evidence.close();
            // 再来一份坏档：先删旧证再改名——只留最近一份（先例 remove+rename 口径）
            QFile f2(path);
            QVERIFY(f2.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f2.write("still broken");
            f2.close();
            badRenamed = false;
            const InboxDocument again = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(again.events.isEmpty());
            QVERIFY(badRenamed);
            QFile evidence2(path + QStringLiteral(".bad"));
            QVERIFY(evidence2.open(QIODevice::ReadOnly));
            QCOMPARE(evidence2.readAll(), QByteArray("still broken")); // 旧证被顶替
            evidence2.close();
        }

        // 场景②：合法空对象 {}——不算坏档，原地保留、空载、不产生 .bad
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{}");
            f.close();
            bool badRenamed = true;
            const InboxDocument empty = loadInboxDocument(dir.path(), &badRenamed);
            QVERIFY(empty.events.isEmpty());
            QVERIFY(!badRenamed);
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
        }

        // 场景③：正常档——原样解析（events/bookmarks 往返），无 .bad
        {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            const QString path = dir.path() + QStringLiteral("/inbox.json");
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QStringLiteral(
                        "{\"version\":1,\"events\":[{\"id\":\"evt-1\",\"source\":\"manual\","
                        "\"text\":\"检查日历\",\"status\":\"pending\"}],"
                        "\"bookmarks\":{\"digest\":123}}")
                        .toUtf8());
            f.close();
            const InboxDocument doc = loadInboxDocument(dir.path());
            QCOMPARE(doc.events.size(), 1);
            QCOMPARE(doc.events[0].id, QStringLiteral("evt-1"));
            QCOMPARE(doc.bookmarks.value(QStringLiteral("digest")), qint64(123));
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(!QFileInfo::exists(path + QStringLiteral(".bad")));
        }
    }

    void agentHarnessQueueCounts()
    {
        // 批4 O-1：设置页状态行计数纯函数——在队=pending 总数，排定=
        // nextAttemptMs>now（退避未到期，0=立即可试计入在队）；非 pending
        // 不计；空档安全。注：「待确认」来自 TS 侧 tasks.json 的 review，
        // 不属 InboxDocument 文档类型，由 GahModule 另行计数（见 .h 注释）
        using namespace goodybox::agentharness;
        const qint64 now = 1'000'000;
        InboxDocument doc;
        AgentEvent due; // 到期：nextAttemptMs=0（立即可试）
        due.id = QStringLiteral("evt-due");
        due.status = QStringLiteral("pending");
        due.nextAttemptMs = 0;
        AgentEvent backoff; // 未到期：退避中
        backoff.id = QStringLiteral("evt-backoff");
        backoff.status = QStringLiteral("pending");
        backoff.nextAttemptMs = now + 60'000;
        AgentEvent dead; // 非 pending：不计
        dead.id = QStringLiteral("evt-dead");
        dead.status = QStringLiteral("dead");
        AgentEvent done; // 非 pending：不计
        done.id = QStringLiteral("evt-done");
        done.status = QStringLiteral("done");
        doc.events = {due, backoff, dead, done};
        const AgentQueueCounts counts = queueCounts(doc, now);
        QCOMPARE(counts.queued, 2); // 总在队 = 全部 pending（含排定子集）
        QCOMPARE(counts.scheduled, 1); // 排定 = 其中退避未到期者
        // 空档安全
        const AgentQueueCounts empty = queueCounts(InboxDocument{}, now);
        QCOMPARE(empty.queued, 0);
        QCOMPARE(empty.scheduled, 0);
    }

    void agentHarnessCountReview()
    {
        // R5-05：状态行「待确认」计数收编纯函数（原 GahModule::queueSummary
        // 内联遍历）。三形态计数与内联版逐分支一致：正常档只数
        // status=="review"（精确匹配，无 title 也计）；坏 JSON 解析得空根
        // 计 0（内联版 fromJson(bad).object()["tasks"].toArray() 同为空数组）；
        // 空档 {} / tasks 键缺失 / tasks 非数组 / 非 object 条目一律 0
        using namespace goodybox::agentharness;
        const QJsonArray tasks = {
            QJsonObject{{QStringLiteral("title"), QStringLiteral("甲")},
                        {QStringLiteral("status"), QStringLiteral("review")}},
            QJsonObject{{QStringLiteral("title"), QStringLiteral("乙")},
                        {QStringLiteral("status"), QStringLiteral("pending")}},
            QJsonObject{{QStringLiteral("title"), QStringLiteral("丙")},
                        {QStringLiteral("status"), QStringLiteral("review")}},
            QJsonObject{{QStringLiteral("status"), QStringLiteral("review")}}, // 无 title 也计
            QJsonObject{{QStringLiteral("title"), QStringLiteral("丁")}},     // 无 status 不计
            QJsonValue(5), // 非 object 条目不计
        };
        QJsonObject normal;
        normal[QStringLiteral("tasks")] = tasks;
        QCOMPARE(countReview(normal), 3);
        // 坏 JSON：QJsonDocument::fromJson 失败档的 .object() 即空根 → 0
        QCOMPARE(countReview(QJsonDocument::fromJson(QByteArrayLiteral("{bad json")).object()), 0);
        // 空档 / tasks 缺失 / tasks 非数组 → 0
        QCOMPARE(countReview(QJsonObject{}), 0);
        QCOMPARE(countReview(QJsonObject{{QStringLiteral("other"), 1}}), 0);
        QCOMPARE(countReview(QJsonObject{{QStringLiteral("tasks"), QStringLiteral("not-array")}}), 0);
    }

    void agentHarnessBackoff()
    {
        using namespace goodybox::agentharness;
        QCOMPARE(nextBackoffMs(1), qint64(60'000));
        QCOMPARE(nextBackoffMs(2), qint64(5 * 60'000));
        QCOMPARE(nextBackoffMs(3), qint64(15 * 60'000));
        QVERIFY(!isDead(0));
        QVERIFY(!isDead(2));
        QVERIFY(isDead(3));
    }

    void agentHarnessOutboxPolicy()
    {
        using namespace goodybox::agentharness;
        OutboxPolicyConfig off; // 默认不启用安静时段
        QVERIFY(!inQuietHours(23, off));
        QVERIFY(notifyAllowed(23, 0, off));

        OutboxPolicyConfig wrap;
        wrap.quietStartHour = 22;
        wrap.quietEndHour = 8;
        QVERIFY(inQuietHours(23, wrap)); // 跨午夜段内
        QVERIFY(inQuietHours(3, wrap));
        QVERIFY(!inQuietHours(12, wrap));
        QVERIFY(!notifyAllowed(23, 0, wrap));
        QVERIFY(notifyAllowed(12, 0, wrap));

        OutboxPolicyConfig straight;
        straight.quietStartHour = 1;
        straight.quietEndHour = 6;
        QVERIFY(inQuietHours(1, straight));
        QVERIFY(inQuietHours(5, straight));
        QVERIFY(!inQuietHours(6, straight)); // 终点本时不静音
        QVERIFY(!inQuietHours(0, straight));

        OutboxPolicyConfig limit; // 日上限
        limit.dailyLimit = 2;
        QVERIFY(notifyAllowed(10, 1, limit));
        QVERIFY(!notifyAllowed(10, 2, limit));
    }

    void agentHarnessWakeBody()
    {
        const QByteArray body = goodybox::agentharness::wakeRequestBody(
            QStringLiteral("manual"), QStringLiteral("检查日历"));
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QCOMPARE(o.value(QStringLiteral("source")).toString(), QStringLiteral("manual"));
        QCOMPARE(o.value(QStringLiteral("text")).toString(), QStringLiteral("检查日历"));
        // 幂等键：事件 id 贯穿投递链（GAH 端按 dedupKey 去重——月报 4 连跑实锤后补）
        const QByteArray keyed = goodybox::agentharness::wakeRequestBody(
            QStringLiteral("schedule"), QStringLiteral("月报探查"),
            QStringLiteral("evt-9"));
        const QJsonObject ko = QJsonDocument::fromJson(keyed).object();
        QCOMPARE(ko.value(QStringLiteral("dedupKey")).toString(), QStringLiteral("evt-9"));
    }

    void agentHarnessScheduleDue()
    {
        using namespace goodybox::agentharness;
        // ---- CRON 语法（T-116）：合法/非法、枚举/区间/步进、dom+dow 取或 ----
        QVERIFY(cronValid(QStringLiteral("0 * * * *")));
        QVERIFY(cronValid(QStringLiteral("*/5 9-17 * * 1-5")));
        QVERIFY(cronValid(QStringLiteral("0 4 1,15 * *")));
        QVERIFY(cronValid(QStringLiteral("30 8 1 * 1")));  // dom+dow 同受限
        QVERIFY(!cronValid(QStringLiteral("* * * *")));    // 四段
        QVERIFY(!cronValid(QStringLiteral("60 * * * *"))); // 分越界
        QVERIFY(!cronValid(QStringLiteral("* * * * 8")));  // 周越界（0-7）
        QVERIFY(!cronValid(QStringLiteral("a * * * *")));  // 非数字

        const QDateTime t(QDate(2026, 12, 2), QTime(15, 0)); // 周三
        QVERIFY(cronMatches(QStringLiteral("0 * * * *"), t));
        QVERIFY(!cronMatches(QStringLiteral("15 * * * *"), t));
        QVERIFY(cronMatches(QStringLiteral("*/15 15 * * *"), t));
        QVERIFY(!cronMatches(QStringLiteral("*/15 16 * * *"), t));
        QVERIFY(cronMatches(QStringLiteral("0 15 2 12 *"), t));
        QVERIFY(!cronMatches(QStringLiteral("0 15 3 12 *"), t));
        QVERIFY(cronMatches(QStringLiteral("0 15 1 * 3"), t));  // dom=1 或 周三 → 命中
        QVERIFY(!cronMatches(QStringLiteral("0 15 1 * 4"), t)); // dom=1 且非周四 → 不命中

        // ---- 两件套到期（T-127 批 2 改口径）：命中分钟触发、同分钟桶防重 ----
        const qint64 now = t.toMSecsSinceEpoch(); // 15:00 整（奇数小时，归纳不发）
        const ScheduleCrons crons;                 // 0 */2 * * * / 0 21 * * *
        const auto first = dueScheduledTasks(now, QHash<QString, qint64>{}, crons);
        QVERIFY(!first.digest);
        QVERIFY(!first.monthly);

        // 归纳：偶数整点命中（14:00 发、15:00 不发）；同分钟桶防重
        const QDateTime evenHour(QDate(2026, 12, 2), QTime(14, 0));
        QVERIFY(dueScheduledTasks(evenHour.toMSecsSinceEpoch(), {}, crons).digest);
        QHash<QString, qint64> firedNow;
        firedNow.insert(QStringLiteral("digest"), evenHour.toMSecsSinceEpoch());
        QVERIFY(!dueScheduledTasks(evenHour.toMSecsSinceEpoch(), firedNow, crons).digest);

        // 月报：每晚 21 点（21 非偶数，归纳同分钟不误发）
        const QDateTime nine(QDate(2026, 12, 2), QTime(21, 0));
        QVERIFY(dueScheduledTasks(nine.toMSecsSinceEpoch(), {}, crons).monthly);
        QVERIFY(!dueScheduledTasks(nine.toMSecsSinceEpoch(), {}, crons).digest);

        // 自定义 CRON：digest "0 16 * * *" → 14:00 不发、16:00 发；
        // 月报改 6 点 → 6:00 发、5:00 不发
        ScheduleCrons ev2;
        ev2.digest = QStringLiteral("0 16 * * *");
        ev2.monthly = QStringLiteral("0 6 * * *");
        const QDateTime twoPm(QDate(2026, 12, 2), QTime(14, 0));
        const QDateTime fourPm(QDate(2026, 12, 2), QTime(16, 0));
        QVERIFY(!dueScheduledTasks(twoPm.toMSecsSinceEpoch(), {}, ev2).digest);
        QVERIFY(dueScheduledTasks(fourPm.toMSecsSinceEpoch(), {}, ev2).digest);
        const QDateTime six(QDate(2026, 12, 2), QTime(6, 0));
        const QDateTime five(QDate(2026, 12, 2), QTime(5, 0));
        QVERIFY(dueScheduledTasks(six.toMSecsSinceEpoch(), {}, ev2).monthly);
        QVERIFY(!dueScheduledTasks(five.toMSecsSinceEpoch(), {}, ev2).monthly);
    }

    // ---- 内置任务 prompt 生成（T-127 批 2）：字面任务头 / 上次归纳时刻
    // 今日与跨日两分支 / 待办开关附加段与收尾裁剪 / 识别词与禁词契约 ----
    void agentHarnessBuiltinTaskText()
    {
        using namespace goodybox::agentharness;
        const QDateTime now(QDate(2026, 12, 6), QTime(21, 0));
        const qint64 nowMs = now.toMSecsSinceEpoch();
        QHash<QString, qint64> lastFired;
        lastFired.insert(QStringLiteral("digest"),
                         QDateTime(QDate(2026, 12, 6), QTime(19, 0)).toMSecsSinceEpoch());

        const QString digest = builtinTaskText(BuiltinTask::Digest, nowMs, lastFired);
        // 任务头字面值（P-109：零推理）
        QVERIFY(digest.contains(QStringLiteral("今天是 2026-12-06（当地时间，下同），不是任何其他日期。")));
        QVERIFY(digest.contains(QStringLiteral("当前时刻 21:00")));
        QVERIFY(digest.contains(QStringLiteral("上次归纳时刻：2026-12-06 19:00（本次只归纳此后的活动）")));
        QVERIFY(digest.contains(QStringLiteral("\"%GOODYBOX_CLI%\" activity_daily"))); // T-147 cmd 口径（bash 的 $VAR/单引号在 cmd 下必坏）
        QVERIFY(digest.contains(QStringLiteral("since")));
        // 开关开：待办附加段 + 收尾待办短语在；两小时口径与 memory 禁写在
        QVERIFY(digest.contains(QStringLiteral("每两小时一次")));
        QVERIFY(digest.contains(QStringLiteral("另外请顺手整理待办")));
        QVERIFY(digest.contains(QStringLiteral("直写制规则")));
        QVERIFY(digest.contains(QStringLiteral("≤10 个汉字")));
        QVERIFY(digest.contains(QStringLiteral("新增/修改了哪些待办及依据要点")));
        QVERIFY(digest.contains(QStringLiteral("不写 memory/ 文件")));
        // TS scheduleKind 契约：识别词在、禁词不在
        QVERIFY(digest.contains(QStringLiteral("定时归纳")));
        QVERIFY(!digest.contains(QStringLiteral("待办自动管理")));
        QVERIFY(!digest.contains(QStringLiteral("月报探查")));

        // 跨日分支：旧 bookmark 是昨天 → 今天 00:00
        QHash<QString, qint64> yesterday;
        yesterday.insert(QStringLiteral("digest"),
                         QDateTime(QDate(2026, 12, 5), QTime(23, 0)).toMSecsSinceEpoch());
        const QString digestCross = builtinTaskText(BuiltinTask::Digest, nowMs, yesterday);
        QVERIFY(digestCross.contains(QStringLiteral("上次归纳时刻：2026-12-06 00:00")));

        // 无 bookmark（首跑）→ 今天 00:00
        const QString digestFresh = builtinTaskText(BuiltinTask::Digest, nowMs, {});
        QVERIFY(digestFresh.contains(QStringLiteral("上次归纳时刻：2026-12-06 00:00")));

        // 月报：字面头在、原文锚点在、无归纳增量行与待办段
        const QString monthly = builtinTaskText(BuiltinTask::Monthly, nowMs, lastFired);
        QVERIFY(monthly.contains(QStringLiteral("当前时刻 21:00")));
        QVERIFY(monthly.contains(QStringLiteral("每天晚上一次")));
        QVERIFY(monthly.contains(QStringLiteral("当月月报无缺漏")));
        QVERIFY(!monthly.contains(QStringLiteral("上次归纳时刻")));
        QVERIFY(!monthly.contains(QStringLiteral("另外请顺手整理待办")));
    }

    // ---- CRON 镜像清单（R5-T06，运行 #5 批 D）：与 TS 侧
    // gah/test/cron-mirror.test.ts 逐字对齐（合法 9 + 非法 13），同一组
    // 表达式字面量两侧判定必须一致，改清单须双侧同步 ----
    void agentHarnessCronMirror()
    {
        using namespace goodybox::agentharness;
        // 合法 9 条
        QVERIFY(cronValid(QStringLiteral("* * * * *")));     // 全星：每分钟
        QVERIFY(cronValid(QStringLiteral("*/5 * * * *")));   // 步进
        QVERIFY(cronValid(QStringLiteral("0 9 * * 1-5")));   // 工作日区间
        QVERIFY(cronValid(QStringLiteral("0 4 1,15 * *")));  // 列表
        QVERIFY(cronValid(QStringLiteral("59 23 31 12 7"))); // 五段边界极值 + 周日 7（归一 0）
        QVERIFY(cronValid(QStringLiteral("0 0 * * 0")));     // 周日 0 形态（0/7 双写口径的另一侧）
        QVERIFY(cronValid(QStringLiteral("1-10,20 */2 * * *"))); // 区间列表 + 步进混合
        QVERIFY(cronValid(QStringLiteral("1-30/5 * * * *"))); // 区间步进（a-b/n）
        QVERIFY(cronValid(QStringLiteral("  0 9 * * *  "))); // 前后空白容错（两侧都按 \s+ 切段）
        // 非法 13 条
        QVERIFY(!cronValid(QStringLiteral("60 * * * *")));   // 分越界（0-59）
        QVERIFY(!cronValid(QStringLiteral("* 24 * * *")));  // 时越界（0-23）
        QVERIFY(!cronValid(QStringLiteral("* * 0 * *")));   // 日越界（1-31）
        QVERIFY(!cronValid(QStringLiteral("* * * 13 *")));  // 月越界（1-12）
        QVERIFY(!cronValid(QStringLiteral("* * * * 8")));   // 周越界（0-7）
        QVERIFY(!cronValid(QStringLiteral("* * * * 8-10"))); // 周越界区间
        QVERIFY(!cronValid(QStringLiteral("* * * *")));     // 缺段（四段）
        QVERIFY(!cronValid(QStringLiteral("* * * * * *"))); // 多段（六段）
        QVERIFY(!cronValid(QStringLiteral("@daily")));      // 简写不支持（零依赖五段解析器）
        QVERIFY(!cronValid(QStringLiteral("@hourly")));     // 简写不支持（同上）
        QVERIFY(!cronValid(QStringLiteral("")));            // 空串
        QVERIFY(!cronValid(QStringLiteral("a * * * *")));   // 非数字
        QVERIFY(!cronValid(QStringLiteral("*/0 * * * *"))); // 步进非正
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

    // ---- T4 网络错误→用户文案映射（UpdateDownloader::downloadFailureMessage） ----
    void update_download_failure_message()
    {
        using UD = goodybox::UpdateDownloader;
        // NoError：无失败文案（调用方按原 NoError 门卫不会进入失败分支）
        QVERIFY(UD::downloadFailureMessage(QNetworkReply::NoError, QString()).isEmpty());
        // 其余错误码统一「下载失败：<errorString>」透传
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::ConnectionRefusedError,
                                            QStringLiteral("Connection refused")),
                 QStringLiteral("下载失败：Connection refused"));
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::HostNotFoundError,
                                            QStringLiteral("Host not found")),
                 QStringLiteral("下载失败：Host not found"));
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::OperationCanceledError,
                                            QStringLiteral("operation canceled")),
                 QStringLiteral("下载失败：operation canceled"));
    }

    // ---- T4 残包判定（UpdateDownloader::isIncompleteInstaller：<5MB 拒装） ----
    void update_incomplete_installer_verdict()
    {
        using UD = goodybox::UpdateDownloader;
        // 残包拒装（临时文件整包删除、下次下载全量重来——本下载器无断点续传）
        QVERIFY(UD::isIncompleteInstaller(0));
        QVERIFY(UD::isIncompleteInstaller(5 * 1024 * 1024 - 1)); // 阈值差一字节：拒
        QVERIFY(!UD::isIncompleteInstaller(5 * 1024 * 1024)); // 恰达阈值：放行
        QVERIFY(!UD::isIncompleteInstaller(60 * 1024 * 1024)); // 正常安装包体量
    }

    // ---- T4 收尾分支先后（网络错误分支先行，残包分支其后；调用点同序） ----
    void update_download_finish_decision_order()
    {
        using goodybox::UpdateDownloader;
        // 分支一命中（网络错误）：文案已定，残包判定不参与收尾
        QVERIFY(!UpdateDownloader::downloadFailureMessage(
            QNetworkReply::TimeoutError, QStringLiteral("timeout")).isEmpty());
        // 无网络错误时才轮到分支二（残包）
        QVERIFY(UpdateDownloader::isIncompleteInstaller(1024));
        QVERIFY(!UpdateDownloader::isIncompleteInstaller(50 * 1024 * 1024));
    }

    // ---- 批4 测试保护网：收件表超限淘汰序（planEviction 纯函数直测） ----

    // E1 全 pending 超限：淘汰最旧（末下标）恰好一条，其余原序保留
    void agent_inbox_eviction_all_pending_oldest()
    {
        using goodybox::planEviction;
        // 按收件表现序构造（enqueue prepend：下标 0 最新、越大越旧）
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < 201; ++i) {
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            e.createdAtMs = 1000 + i;
            events.prepend(e); // prepend 后下标 200 = createdAt 1000（最旧）
        }
        const QVector<int> evict = planEviction(events, goodybox::kInboxMaxEvents);
        QCOMPARE(evict.size(), 1);
        QCOMPARE(evict.front(), 200); // 淘汰最旧一条
        QCOMPARE(events.at(evict.front()).createdAtMs, qint64(1000));
    }

    // E2 终态先于活事件：done/dead 无论下标新旧一律先进淘汰名单，名额有
    // 富余才轮到最旧 pending
    void agent_inbox_eviction_terminal_first()
    {
        using goodybox::planEviction;
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < 205; ++i) { // 下标 0 最新（createdAtMs 递减）
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            e.createdAtMs = 10000 - i;
            events.append(e);
        }
        events[150].status = QStringLiteral("done"); // 较旧终态
        events[60].status = QStringLiteral("dead");  // 较新终态
        const QVector<int> evict = planEviction(events, goodybox::kInboxMaxEvents);
        QCOMPARE(evict.size(), 5); // 超 5 条
        QVERIFY(evict.contains(150)); // 终态全在列（即便比多数 pending 新）
        QVERIFY(evict.contains(60));
        QVERIFY(evict.contains(204)); // 剩余名额给最旧 pending
        QVERIFY(evict.contains(203));
        QVERIFY(evict.contains(202));
        for (int i = 1; i < evict.size(); ++i) // 升序输出约定（调用方降序移除）
            QVERIFY(evict.at(i - 1) < evict.at(i));
    }

    // E3 恰 200 不淘汰（上界边界；含终态混布同样不淘汰）
    void agent_inbox_eviction_at_limit_boundary()
    {
        using goodybox::planEviction;
        QVector<goodybox::agentharness::AgentEvent> events;
        for (int i = 0; i < goodybox::kInboxMaxEvents; ++i) {
            goodybox::agentharness::AgentEvent e;
            e.status = QStringLiteral("pending");
            events.append(e);
        }
        QVERIFY(planEviction(events, goodybox::kInboxMaxEvents).isEmpty());
        events.last().status = QStringLiteral("done");
        QVERIFY(planEviction(events, goodybox::kInboxMaxEvents).isEmpty());
    }

    // ---- 批4：DSH 清场一次性判定（GahModule::dshSweepNeeded 纯函数直测） ----
    void gah_dsh_sweep_one_shot_decision()
    {
        // 完成标记缺失 → 执行扫描；标记已在 → 跳过（清场目标 @deepseek-ai
        // 已绝迹，清完一次即永久免扫；标记写入失败不阻断，下次启动重扫）
        QVERIFY(goodybox::dshSweepNeeded(false));
        QVERIFY(!goodybox::dshSweepNeeded(true));
    }

    // ============================================================
    // ---- T-130：待办云同步域逻辑（协议真源 server/docs/protocol.md） ----
    // ============================================================

    // 条目拍平映射与协议 JSON 往返；ai 过滤唯一滤网
    void sync_types_mapping_and_filter()
    {
        CalendarTaskItem t;
        t.text = QStringLiteral("交月报");
        t.title = QStringLiteral("月报");
        t.description = QStringLiteral("含数据表");
        t.done = true;
        t.time = QStringLiteral("14:30");
        t.id = QStringLiteral("1a2b3c4d");
        t.remindMinutes = 15;
        t.notified = true; // 本地态，不上协议
        t.ai = true;       // 本地态，不上协议

        const SyncItem it = calendarToSyncItem(QDate(2026, 12, 9), t);
        QCOMPARE(it.uuid, QStringLiteral("1a2b3c4d"));
        QCOMPARE(it.date, QDate(2026, 12, 9));
        QCOMPARE(it.title, QStringLiteral("月报"));
        QCOMPARE(it.desc, QStringLiteral("含数据表"));
        QVERIFY(it.done);
        QCOMPARE(it.time, QStringLiteral("14:30"));
        QCOMPARE(it.remindMinutes, 15);
        QVERIFY(!it.deleted);

        // JSON 往返：协议字段保真
        const SyncItem back = SyncItem::fromJson(it.toJson());
        QCOMPARE(back.uuid, it.uuid);
        QCOMPARE(back.date, it.date);
        QCOMPARE(back.title, it.title);
        QCOMPARE(back.done, it.done);
        QCOMPARE(back.remindMinutes, it.remindMinutes);
        QCOMPARE(back.updatedAt, it.updatedAt);

        // 反向映射：协议字段回桌面结构（ai/notified 恒默认 false——本地态
        // 不来自协议；原位更新路径由面板槽保留现值）
        const CalendarTaskItem c = syncItemToCalendar(it);
        QCOMPARE(c.id, QStringLiteral("1a2b3c4d"));
        QCOMPARE(c.title, QStringLiteral("月报"));
        QVERIFY(!c.notified);
        QVERIFY(!c.ai);

        // filterVisible：ai 条目不进同步面（ai 条目不出桌面）
        QVector<SyncEntry> entries;
        CalendarTaskItem user;
        user.text = QStringLiteral("用户条目");
        CalendarTaskItem ghost;
        ghost.text = QStringLiteral("幽灵");
        ghost.ai = true;
        entries.append(SyncEntry{QDate(2026, 12, 9), user});
        entries.append(SyncEntry{QDate(2026, 12, 9), ghost});
        QCOMPARE(filterVisible(entries).size(), 1);
        QCOMPARE(filterVisible(entries).first().item.text, QStringLiteral("用户条目"));
    }

    // 本地变更检测（T-132 两段式）：有基线的编辑/删除检出并盖 pending 时间戳
    //（不刷新）；无基线条目进 unbaselined 不盖时间戳；notified 翻转不算变更
    void sync_detect_local_changes()
    {
        SyncState state;
        const QDate d(2026, 12, 9);

        CalendarTaskItem a;
        a.text = QStringLiteral("已有条目");
        a.id = QStringLiteral("aaaa0001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, a});

        // 基线镜像（= 上次同步完成的副本）
        SyncItem ma = calendarToSyncItem(d, a);
        ma.updatedAt = 1000;
        state.items.insert(ma.uuid, ma);

        // 内容无变化 → 无检出；notified 翻转不是变更（不在同步面）
        const LocalDiff diff0 = detectLocalChanges(state, current, 2000);
        QVERIFY(diff0.confirmed.isEmpty() && diff0.unbaselined.isEmpty());
        QVERIFY(state.pending.isEmpty());

        // 本地修改（done 翻转）→ confirmed，pending 盖 2000
        current[0].item.done = true;
        const LocalDiff hit1 = detectLocalChanges(state, current, 2000);
        QCOMPARE(hit1.confirmed.size(), 1);
        QVERIFY(hit1.confirmed.contains(QStringLiteral("aaaa0001")));
        QCOMPARE(state.pending.value(QStringLiteral("aaaa0001")), qint64(2000));

        // 再次检测（时间已到 5000）不刷新时间戳
        detectLocalChanges(state, current, 5000);
        QCOMPARE(state.pending.value(QStringLiteral("aaaa0001")), qint64(2000));

        // 无基线条目：进 unbaselined，不盖 pending（T-132 修正核心）
        CalendarTaskItem fresh;
        fresh.text = QStringLiteral("新机子上的老条目");
        fresh.id = QStringLiteral("bbbb0002");
        current.append(SyncEntry{d, fresh});
        const LocalDiff hit2 = detectLocalChanges(state, current, 6000);
        QVERIFY(hit2.unbaselined.contains(QStringLiteral("bbbb0002")));
        QVERIFY(!hit2.confirmed.contains(QStringLiteral("bbbb0002")));
        QVERIFY(!state.pending.contains(QStringLiteral("bbbb0002")));

        // 本地删除（有基线，快照缺条）→ confirmed；镜像墓碑不重发
        state.items.insert(QStringLiteral("dead0001"), [&] {
            SyncItem gone;
            gone.uuid = QStringLiteral("dead0001");
            gone.deleted = true;
            gone.updatedAt = 500;
            return gone;
        }());
        QVector<SyncEntry> current3; // 快照为空：有基线的条目走消失检测
        const LocalDiff hit3 = detectLocalChanges(state, current3, 7000);
        QVERIFY(hit3.confirmed.contains(QStringLiteral("aaaa0001")));
        QVERIFY(!hit3.confirmed.contains(QStringLiteral("dead0001"))); // 墓碑不重发
    }

    // T-132 策略专项：A 老版本登录不得以本地为准——无基线条目与云端同 uuid
    // 冲突时，服务端版本无条件落镜像并覆盖本地，本地旧副本不得以新时间戳
    // 推送压制服务端
    void sync_fresh_baseline_server_authoritative()
    {
        SyncState state; // 镜像空 = 首次登录/状态归零
        const QDate d(2026, 12, 9);
        CalendarTaskItem staleLocal;
        staleLocal.text = QStringLiteral("A 机的旧内容");
        staleLocal.id = QStringLiteral("job00001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, staleLocal});

        // 检测：X 进 unbaselined，绝不盖 pending
        const LocalDiff diff = detectLocalChanges(state, current, 9000);
        QVERIFY(diff.unbaselined.contains(QStringLiteral("job00001")));
        QVERIFY(state.pending.isEmpty());

        // 拉取：服务端有同 uuid 的较新版本（B 机编辑过）
        SyncItem remoteNew;
        remoteNew.uuid = QStringLiteral("job00001");
        remoteNew.date = d;
        remoteNew.text = QStringLiteral("B 机的新内容");
        remoteNew.updatedAt = 5000;
        const QVector<SyncItem> applied = applyRemoteChanges(state, {remoteNew});
        QCOMPARE(applied.size(), 1);
        QVERIFY(state.pending.isEmpty()); // 无基线条目不被 pending 保护

        // 定性：X 已进镜像 → 服务端权威生效，不产生推送
        finalizeUnbaselined(state, diff.unbaselined, 9001);
        QVERIFY(state.pending.isEmpty());
        QVERIFY(buildPushBatch(state, current, 9001).isEmpty());
        QCOMPARE(state.items.value(QStringLiteral("job00001")).text,
                 QStringLiteral("B 机的新内容"));
    }

    // T-132 策略专项：无基线条目服务端没有 = 本地真新 → finalize 后推送
    void sync_fresh_baseline_local_new_pushed()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        CalendarTaskItem mine;
        mine.text = QStringLiteral("只在 A 机存在的条目");
        mine.id = QStringLiteral("mine0001");
        QVector<SyncEntry> current;
        current.append(SyncEntry{d, mine});

        const LocalDiff diff = detectLocalChanges(state, current, 100);
        QVERIFY(diff.unbaselined.contains(QStringLiteral("mine0001")));
        // 拉取：服务端空（无远端变更可应用）
        QVERIFY(applyRemoteChanges(state, {}).isEmpty());
        // 定性：仍无镜像 → 本地真新 → pending
        finalizeUnbaselined(state, diff.unbaselined, 200);
        QCOMPARE(state.pending.value(QStringLiteral("mine0001")), qint64(200));
        const QVector<SyncItem> batch = buildPushBatch(state, current, 300);
        QCOMPARE(batch.size(), 1);
        QCOMPARE(batch.first().uuid, QStringLiteral("mine0001"));
    }

    // T-132 策略专项：离线「先增后删」不产生任何痕迹（从未上云就删除）
    void sync_offline_add_delete_no_trace()
    {
        SyncState state;
        QVector<SyncEntry> empty; // 删除后快照无此条目
        const LocalDiff diff = detectLocalChanges(state, empty, 100);
        QVERIFY(diff.confirmed.isEmpty() && diff.unbaselined.isEmpty());
        QVERIFY(state.pending.isEmpty());
        QVERIFY(buildPushBatch(state, empty, 200).isEmpty());
    }

    // T-132 策略专项：已上云条目本地删除 → 墓碑推送传播
    void sync_delete_after_sync_propagates()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        SyncItem mirror;
        mirror.uuid = QStringLiteral("gone00001");
        mirror.date = d;
        mirror.text = QStringLiteral("已同步的条目");
        mirror.updatedAt = 100;
        state.items.insert(mirror.uuid, mirror);
        QVector<SyncEntry> current; // 本地已删：快照缺条
        const LocalDiff diff = detectLocalChanges(state, current, 500);
        QVERIFY(diff.confirmed.contains(QStringLiteral("gone00001")));
        const QVector<SyncItem> batch = buildPushBatch(state, current, 600);
        QCOMPARE(batch.size(), 1);
        QVERIFY(batch.first().deleted);
        QCOMPARE(batch.first().updatedAt, qint64(600));
    }

    // 远端应用 LWW：新条目应用；陈旧跳过；本地 pending 更新跳过（镜像不动）；
    // 远端更新压过本地 pending；墓碑入累积待移除；镜像/pending 联动正确
    void sync_apply_remote_lww()
    {
        SyncState state;
        SyncItem mirror;
        mirror.uuid = QStringLiteral("aaaa0001");
        mirror.date = QDate(2026, 12, 9);
        mirror.text = QStringLiteral("旧内容");
        mirror.updatedAt = 1000;
        state.items.insert(mirror.uuid, mirror);
        state.pending.insert(QStringLiteral("aaaa0001"), 500); // 本地编辑早于远端

        SyncItem remote = mirror;
        remote.text = QStringLiteral("远端新内容");
        remote.updatedAt = 2000; // 远端晚于本地编辑(500) → 远端胜

        const QVector<SyncItem> applied = applyRemoteChanges(state, {remote});
        QCOMPARE(applied.size(), 1);
        QVERIFY(state.pending.isEmpty()); // 远端覆盖未同步本地态
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("远端新内容"));

        // 陈旧远端（updated_at <= 镜像）跳过
        SyncItem stale = remote;
        stale.updatedAt = 2000;
        QVERIFY(applyRemoteChanges(state, {stale}).isEmpty());
        stale.updatedAt = 1500;
        QVERIFY(applyRemoteChanges(state, {stale}).isEmpty());

        // 本地 pending 更新（编辑晚于远端）→ 跳过应用，镜像不动（保持本地
        // 变更可检出，推送批随后胜出）
        state.pending.insert(QStringLiteral("aaaa0001"), 3000);
        SyncItem remoteNewer = remote;
        remoteNewer.text = QStringLiteral("远端更新的内容");
        remoteNewer.updatedAt = 2500;
        QVERIFY(applyRemoteChanges(state, {remoteNewer}).isEmpty());
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("远端新内容"));

        // 远端墓碑：新 uuid 入镜像（游标推进防重拉），累积待移除（date 协议必填）
        SyncItem tomb;
        tomb.uuid = QStringLiteral("bbbb0002");
        tomb.date = QDate(2026, 12, 9);
        tomb.deleted = true;
        tomb.updatedAt = 3000;
        const QVector<SyncItem> applied2 = applyRemoteChanges(state, {tomb});
        QCOMPARE(applied2.size(), 1);
        QVERIFY(state.items.value(QStringLiteral("bbbb0002")).deleted);

        // 非法条目（uuid 空 / date 非法）整条跳过
        SyncItem bad;
        bad.updatedAt = 9999;
        bad.date = QDate(2026, 12, 9);
        QVERIFY(applyRemoteChanges(state, {bad}).isEmpty());
        bad.uuid = QStringLiteral("cccc0003");
        bad.date = QDate();
        QVERIFY(applyRemoteChanges(state, {bad}).isEmpty());
    }

    // 推送批构建与结果结算：活条目取当前内容、本地删除出墓碑、孤儿 pending
    // 清理；applied:true 写镜像清 pending，applied:false 保持待下轮拉取
    void sync_push_batch_and_commit()
    {
        SyncState state;
        const QDate d(2026, 12, 9);
        SyncItem mirror;
        mirror.uuid = QStringLiteral("aaaa0001");
        mirror.date = d;
        mirror.text = QStringLiteral("已同步");
        mirror.updatedAt = 100;
        state.items.insert(mirror.uuid, mirror);
        // cccc0003 镜像（本地删除的是已同步条目）
        state.items.insert(QStringLiteral("cccc0003"), [&] {
            SyncItem gone;
            gone.uuid = QStringLiteral("cccc0003");
            gone.date = QDate(2026, 12, 9);
            gone.text = QStringLiteral("被删的条目");
            gone.updatedAt = 100;
            return gone;
        }());
        // aaaa0001：本地修改（快照在）；bbbb0002：本地新条目（镜像无）；
        // cccc0003：本地删除（快照缺、镜像有）；dddd0004：孤儿（快照缺镜像无）
        state.pending.insert(QStringLiteral("aaaa0001"), 10);
        state.pending.insert(QStringLiteral("bbbb0002"), 10);
        state.pending.insert(QStringLiteral("cccc0003"), 10);
        state.pending.insert(QStringLiteral("dddd0004"), 10);

        // aaaa0001 当前内容 = 镜像内容的桌面形态 + 本地新文案（SyncEntry 拍平）
        CalendarTaskItem ca = syncItemToCalendar(mirror);
        ca.text = QStringLiteral("本地新文案");
        QVector<SyncEntry> current;
        CalendarTaskItem b;
        b.text = QStringLiteral("新条目");
        b.id = QStringLiteral("bbbb0002");
        current.append(SyncEntry{d, ca});
        current.append(SyncEntry{d, b});

        const QVector<SyncItem> batch = buildPushBatch(state, current, 7777);
        QCOMPARE(batch.size(), 3); // 孤儿 dddd0004 直接清理，不进批
        QVERIFY(state.pending.isEmpty() || !state.pending.contains(QStringLiteral("dddd0004")));
        const auto findInBatch = [&batch](const QString &uuid) -> const SyncItem * {
            for (const SyncItem &it : batch)
                if (it.uuid == uuid)
                    return &it;
            return nullptr;
        };
        const SyncItem *pa = findInBatch(QStringLiteral("aaaa0001"));
        QVERIFY(pa);
        QCOMPARE(pa->text, QStringLiteral("本地新文案"));
        QCOMPARE(pa->updatedAt, qint64(7777));
        QVERIFY(!pa->deleted);
        const SyncItem *pb = findInBatch(QStringLiteral("bbbb0002"));
        QVERIFY(pb && pb->text == QStringLiteral("新条目"));
        const SyncItem *pc = findInBatch(QStringLiteral("cccc0003"));
        QVERIFY(pc && pc->deleted && pc->updatedAt == 7777);

        // 结算：aaaa0001/bbbb0002 服务端接受，cccc0003 被拒（服务端有更新
        // 版本）。applied 与批按位对应，批内顺序是 QHash 迭代序（进程随机），
        // 标志必须按 uuid 生成，不能按假想顺序硬编码
        QVector<bool> appliedFlags;
        for (const SyncItem &it : batch)
            appliedFlags.append(it.uuid != QStringLiteral("cccc0003"));
        commitPushResults(state, batch, appliedFlags);
        QCOMPARE(state.items.value(QStringLiteral("aaaa0001")).text,
                 QStringLiteral("本地新文案"));
        QCOMPARE(state.items.value(QStringLiteral("bbbb0002")).updatedAt, qint64(7777));
        QVERIFY(state.pending.contains(QStringLiteral("cccc0003"))); // 保持待下轮
        QVERIFY(!state.pending.contains(QStringLiteral("aaaa0001")));
        QVERIFY(!state.pending.contains(QStringLiteral("bbbb0002")));
    }

    // 状态持久化：save/load 往返；坏档 .bad 留证后空载（不覆盖式修复）
    void sync_state_persistence_and_bad_file()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Paths::setDataRootOverride(tmp.path()); // P-114 纪律：状态走 dataRoot 出口

        SyncState state;
        state.cursor = 42;
        SyncItem it;
        it.uuid = QStringLiteral("1a2b3c4d");
        it.date = QDate(2026, 12, 9);
        it.text = QStringLiteral("交月报");
        it.updatedAt = 1765263000000;
        state.items.insert(it.uuid, it);
        state.pending.insert(QStringLiteral("eeee0005"), 1234);
        state.save();

        const SyncState loaded = SyncState::load();
        QCOMPARE(loaded.cursor, qint64(42));
        QCOMPARE(loaded.items.value(QStringLiteral("1a2b3c4d")).text,
                 QStringLiteral("交月报"));
        QCOMPARE(loaded.pending.value(QStringLiteral("eeee0005")), qint64(1234));

        // 坏档：改名 .bad 留证 + 空载（下轮对账自愈：重拉 + 本地 diff 重推）
        const QString path = Paths::syncDir() + QStringLiteral("/state.json");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{not-json");
        f.close();
        const SyncState recovered = SyncState::load();
        QCOMPARE(recovered.cursor, qint64(0));
        QVERIFY(recovered.items.isEmpty());
        QVERIFY(QFile::exists(path + QStringLiteral(".bad")));

        Paths::setDataRootOverride(QString());
    }

    // 对账退避阶梯（§2.5）：30s→1min→2min→5min 封顶；负数入参钳制为首次档
    void sync_reconcile_backoff_progression()
    {
        QCOMPARE(nextReconcileBackoffMs(0), 30'000);
        QCOMPARE(nextReconcileBackoffMs(1), 60'000);
        QCOMPARE(nextReconcileBackoffMs(2), 120'000);
        QCOMPARE(nextReconcileBackoffMs(3), 300'000); // 进入封顶
        QCOMPARE(nextReconcileBackoffMs(9), 300'000); // 封顶不再增长
        QCOMPARE(nextReconcileBackoffMs(-4), 30'000); // 负数：钳制，有定义行为
    }
};

QTEST_MAIN(DomainTests)
#include "domain_tests.moc"
