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

#include <memory>
#include <vector>
#include "core/annotation/AnnotationCanvas.h"
#include "core/calendar/CalendarLayout.h"
#include "core/box/BoxLayout.h"
#include "core/box/BoxCatalog.h"
#include "mcpserver/McpTools.h"
#include "core/calendar/CalendarSettings.h"
#include "core/calendar/CalendarTheme.h"
#include "core/calendar/CalendarTaskStore.h"
#include "core/calendar/ChineseCalendar.h"
#include "core/calendar/TodoScheduler.h"
#include "core/annotation/AnnotationItem.h"
#include "core/annotation/AnnotationPainter.h"
#include "core/capture/QrScanner.h"
#include "core/hotkey/HotKeyNames.h"
#include "core/monitor/ActivityStore.h"
#include "core/monitor/ClipboardCodec.h"
#include "core/monitor/ImeCommitDetector.h"
#include "core/monitor/InputActivityMonitor.h"
#include "core/monitor/OwnWriteGuard.h"
#include "core/monitor/SnapshotOcrPipeline.h"
#include "core/monitor/TextMirrorMonitor.h"
#include "core/monitor/UiaTextReader.h"
#include "core/ocr/RapidOcrService.h"
#include "core/paths/Paths.h"
#include "core/settings/Settings.h"
#include "app/modules/dsh/DshProvision.h"
#include "core/update/UpdateChecker.h"
#include "core/update/DshDesktopSetupService.h"
#include "app/CaptureHistoryJob.h"
#include "core/translation/Languages.h"
#include "core/translation/Translator.h"
#include "ui/ThemeColors.h"
#include "ui/theming/FluentTheme.h"
#include "ui/capture/OutputController.h" // 保存默认文件名纯逻辑用例
#include "core/search/FileIndex.h"       // T-093 全盘秒搜域逻辑
#include "core/search/SearchQuery.h"
#include "core/search/SnapshotSearcher.h"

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

    // ---- FluentTokens（2026-11-19 Fluent 改版：token 表完整性 + 明暗两套
    // 关键值；原 ThemeColors"无灰字"约定已被 Fluent 文本四档取代） ----
    void theme_colors_light_and_dark()
    {
        const FluentTokens light = fluentTheme(false);
        const FluentTokens dark = fluentTheme(true);
        QVERIFY(!light.dark);
        QVERIFY(dark.dark);
        // 基底：浅色 #F3F3F3 / 深色 #202020（Win11 SolidBackgroundFillColorBase）
        QCOMPARE(QByteArray(light.bgBase), QByteArray("#F3F3F3"));
        QCOMPARE(QByteArray(dark.bgBase), QByteArray("#202020"));
        // 卡面：浅色纯白 / 深色 #2A2A2A（Win11 CardBackgroundFillColorDefault）
        QCOMPARE(QByteArray(light.bgCard), QByteArray("#FFFFFF"));
        QCOMPARE(QByteArray(dark.bgCard), QByteArray("#2A2A2A"));
        // 文本四档齐全（主/次/三级/禁用），主文本浅深反转
        QVERIFY(light.textPrimary && light.textSecondary
                && light.textTertiary && light.textDisabled);
        QVERIFY(dark.textPrimary && dark.textSecondary
                && dark.textTertiary && dark.textDisabled);
        QCOMPARE(QByteArray(dark.textPrimary), QByteArray("#FFFFFF"));
        QVERIFY(QByteArray(light.textPrimary) != QByteArray(dark.textPrimary));
        // 品牌主色保留：浅色 #2B6FF2；深色套预提亮为 #5B93FF；accent 实底文字白
        QCOMPARE(QByteArray(light.accent), QByteArray("#2B6FF2"));
        QCOMPARE(QByteArray(dark.accent), QByteArray("#5B93FF"));
        QCOMPARE(QByteArray(light.onAccent), QByteArray("#FFFFFF"));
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
        // assets 命中 GoodyBox-Setup-*.exe → 返回首个命中的 browser_download_url
        QJsonArray assets;
        assets.append(QJsonObject{
            {"name", QStringLiteral("GoodyBox-Setup-0.6.0.exe")},
            {"browser_download_url",
             QStringLiteral("https://github.com/x/y/releases/download/v0.6.0/GoodyBox-Setup-0.6.0.exe")}});
        assets.append(QJsonObject{{"name", QStringLiteral("Source code (zip)")}});
        QCOMPARE(installerUrlFromAssets(assets),
                 QStringLiteral("https://github.com/x/y/releases/download/v0.6.0/GoodyBox-Setup-0.6.0.exe"));

        // 非 Setup 资产（源码包/校验文件）不命中
        QJsonArray nonSetup;
        nonSetup.append(QJsonObject{{"name", QStringLiteral("goodybox-0.6.0.zip")},
                                    {"browser_download_url", QStringLiteral("https://host/x.zip")}});
        QVERIFY(installerUrlFromAssets(nonSetup).isEmpty());

        // 无 assets / 有资产但缺直链 → 空（上层仅提示跳转下载页）
        QVERIFY(installerUrlFromAssets(QJsonArray{}).isEmpty());
        QJsonArray noUrl;
        noUrl.append(QJsonObject{{"name", QStringLiteral("GoodyBox-Setup-1.exe")}});
        QVERIFY(installerUrlFromAssets(noUrl).isEmpty());

        // 首个资产不匹配时继续向后找；匹配大小写不敏感
        QJsonArray later;
        later.append(QJsonObject{{"name", QStringLiteral("SHA256SUMS")}});
        later.append(QJsonObject{{"name", QStringLiteral("goodybox-setup-0.7.0.exe")},
                                 {"browser_download_url", QStringLiteral("https://host/setup.exe")}});
        QCOMPARE(installerUrlFromAssets(later), QStringLiteral("https://host/setup.exe"));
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
    //      override 注入只影响 dataRoot 系，calendar/box/dshHome 不受牵连 ----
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
        QCOMPARE(Paths::dshHome(),
                 QDir(base + QStringLiteral("/GoodyBox/dsh")).absolutePath());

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

    // ---- DshProvision 预置 JSON 纯函数（P1-3）：空表注入/已有不覆盖/坏档不碰 ----
    void dsh_provision_workspace_injection()
    {
        // 空注册表（骨架）→ 注入一条，字段逐一对照官方 workspaceRecord 约定
        QJsonObject reg = DshProvision::workspaceRegistrySkeleton();
        const QString wsDir = QStringLiteral(
            "C:/Users/u/AppData/Local/GoodyBox/calendar/dsh-workspace");
        QVERIFY(DshProvision::injectDefaultWorkspace(
            reg, QStringLiteral("id-1"), wsDir,
            QStringLiteral("2026-11-30T10:00:00.000Z")));
        const QJsonArray ids = reg.value(QLatin1String("global"))
                                   .toObject()
                                   .value(QLatin1String("workspaceIds"))
                                   .toArray();
        QCOMPARE(ids.size(), 1);
        QCOMPARE(ids.at(0).toString(), QStringLiteral("id-1"));
        const QJsonObject rec = reg.value(QLatin1String("tables"))
                                    .toObject()
                                    .value(QLatin1String("workspaces"))
                                    .toObject()
                                    .value(QStringLiteral("id-1"))
                                    .toObject();
        QCOMPARE(rec.value(QLatin1String("path")).toString(),
                 QDir::toNativeSeparators(wsDir)); // fs.realpath 规范路径口径
        QCOMPARE(rec.value(QLatin1String("title")).toString(),
                 QStringLiteral("GoodyBox 默认工作区"));
        QCOMPARE(rec.value(QLatin1String("createdAt")).toString(),
                 QStringLiteral("2026-11-30T10:00:00.000Z"));

        // 已有不覆盖：注册表已有任一工作区 → 拒绝注入且原内容不动
        QVERIFY(!DshProvision::injectDefaultWorkspace(
            reg, QStringLiteral("id-2"), QStringLiteral("X"),
            QStringLiteral("2026-11-30T11:00:00.000Z")));
        QCOMPARE(reg.value(QLatin1String("global"))
                     .toObject()
                     .value(QLatin1String("workspaceIds"))
                     .toArray()
                     .size(),
                 1);

        // 坏档不碰：缺 global.initialized（异构/半截档）→ 拒绝且不改写
        QJsonObject bad{{QLatin1String("unit"),
                         QJsonObject{{QLatin1String("name"), QStringLiteral("workspace")},
                                     {QLatin1String("version"), 2}}}};
        QVERIFY(!DshProvision::injectDefaultWorkspace(
            bad, QStringLiteral("id"), QStringLiteral("d"), QStringLiteral("t")));
        QVERIFY(!bad.contains(QLatin1String("global")));
    }


    void dsh_provision_schedule_injection()
    {
        // 空任务表（骨架）→ 注入一条；now 用 UTC 显式构造，任何机器时区下
        // scheduledAt 断言值恒定
        QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
        QVERIFY(DshProvision::injectDailyDigestSchedule(
            doc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
        const QJsonObject record =
            doc.value(QLatin1String("tables"))
                .toObject()
                .value(QLatin1String("tasks"))
                .toObject()
                .value(QStringLiteral("goodybox-daily-digest"))
                .toObject()
                .value(QLatin1String("record"))
                .toObject();
        QCOMPARE(record.value(QLatin1String("kind")).toString(), QStringLiteral("cron"));
        // T-089：全天每小时窗口
        QCOMPARE(record.value(QLatin1String("expression")).toString(),
                 QStringLiteral("0 * * * *"));
        QCOMPARE(record.value(QLatin1String("timeZone")).toString(),
                 QStringLiteral("Asia/Shanghai"));
        QCOMPARE(record.value(QLatin1String("prompt")).toString(),
                 DshProvision::schedulePrompt());
        // T-099：target = new（每次投递新建会话）+ create.cwd 关联默认工作区
        const QJsonObject target =
            doc.value(QLatin1String("tables"))
                .toObject()
                .value(QLatin1String("tasks"))
                .toObject()
                .value(QStringLiteral("goodybox-daily-digest"))
                .toObject()
                .value(QLatin1String("target"))
                .toObject();
        QCOMPARE(target.value(QLatin1String("kind")).toString(), QStringLiteral("new"));
        {
            const QString wsDir = CalendarSettings::dataDir()
                                  + QStringLiteral("/dsh-workspace");
            const QString canon = QDir(wsDir).canonicalPath();
            QCOMPARE(target.value(QLatin1String("create"))
                         .toObject()
                         .value(QLatin1String("cwd"))
                         .toString(),
                     canon.isEmpty() ? wsDir : canon);
        }
        // 8:30 → 截断到整点 8:00 再 +1h = 9:00
        QCOMPARE(record.value(QLatin1String("scheduledAt")).toString(),
                 QStringLiteral("2026-11-30T09:00:00.000Z"));

        // 全天窗口：20:30 → 21:00（不再有 9-21 钳制）
        QJsonObject docEdge = DshProvision::scheduleRegistrySkeleton();
        QVERIFY(DshProvision::injectDailyDigestSchedule(
            docEdge, QDateTime(QDate(2026, 11, 30), QTime(20, 30, 0), Qt::UTC)));
        QCOMPARE(docEdge.value(QLatin1String("tables"))
                     .toObject()
                     .value(QLatin1String("tasks"))
                     .toObject()
                     .value(QStringLiteral("goodybox-daily-digest"))
                     .toObject()
                     .value(QLatin1String("record"))
                     .toObject()
                     .value(QLatin1String("scheduledAt"))
                     .toString(),
                 QStringLiteral("2026-11-30T21:00:00.000Z"));

        // 深夜同样 +1h：21:30 → 22:00（T-089 前为次日 9 点）
        QJsonObject docLate = DshProvision::scheduleRegistrySkeleton();
        QVERIFY(DshProvision::injectDailyDigestSchedule(
            docLate, QDateTime(QDate(2026, 11, 30), QTime(21, 30, 0), Qt::UTC)));
        QCOMPARE(docLate.value(QLatin1String("tables"))
                     .toObject()
                     .value(QLatin1String("tasks"))
                     .toObject()
                     .value(QStringLiteral("goodybox-daily-digest"))
                     .toObject()
                     .value(QLatin1String("record"))
                     .toObject()
                     .value(QLatin1String("scheduledAt"))
                     .toString(),
                 QStringLiteral("2026-11-30T22:00:00.000Z"));

        // 已有不覆盖：任务表非空 → 拒绝
        QVERIFY(!DshProvision::injectDailyDigestSchedule(
            doc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));

        // 坏档不碰：unit 头缺失 → 拒绝且不改写
        QJsonObject bad{{QLatin1String("global"), QJsonObject{}}};
        QVERIFY(!DshProvision::injectDailyDigestSchedule(
            bad, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
        QVERIFY(!bad.contains(QLatin1String("tables")));
    }

    // ---- P2-2 托管任务升级：版本化逐字比对（旧版→原位升级；用户改造/最新版/已删→不动） ----
    void dsh_provision_schedule_upgrade()
    {
        // 构造含 v1 prompt 的已种任务（模拟 T-083 旧版种子 + 用户暂停过）
        QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
        QVERIFY(DshProvision::injectDailyDigestSchedule(
            doc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
        QJsonObject entry = doc.value(QLatin1String("tables"))
                                .toObject()
                                .value(QLatin1String("tasks"))
                                .toObject()
                                .value(QStringLiteral("goodybox-daily-digest"))
                                .toObject();
        QJsonObject v1Record = entry.value(QLatin1String("record")).toObject();
        v1Record.insert(QLatin1String("prompt"), DshProvision::schedulePromptLegacy());
        // 旧窗口表达式（T-089 前的种子）：升级应连带刷到全天
        v1Record.insert(QLatin1String("expression"), QStringLiteral("0 9-21 * * *"));
        entry.insert(QLatin1String("record"), v1Record);
        entry.insert(QLatin1String("status"), QStringLiteral("paused")); // 用户暂停过
        QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
        QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
        tasks.insert(QStringLiteral("goodybox-daily-digest"), entry);
        tables.insert(QLatin1String("tasks"), tasks);
        doc.insert(QLatin1String("tables"), tables);

        // v1 prompt → 原位升级；status/触发配置/历史不动
        QVERIFY(DshProvision::upgradeManagedDigestTask(
            doc, QStringLiteral("2026-11-30T09:00:00.000Z")));
        entry = doc.value(QLatin1String("tables"))
                    .toObject()
                    .value(QLatin1String("tasks"))
                    .toObject()
                    .value(QStringLiteral("goodybox-daily-digest"))
                    .toObject();
        QCOMPARE(entry.value(QLatin1String("record"))
                     .toObject()
                     .value(QLatin1String("prompt"))
                     .toString(),
                 DshProvision::schedulePrompt());
        // 表达式随 prompt 一并升级到全天窗口（T-089）
        QCOMPARE(entry.value(QLatin1String("record"))
                     .toObject()
                     .value(QLatin1String("expression"))
                     .toString(),
                 QStringLiteral("0 * * * *"));
        QCOMPARE(entry.value(QLatin1String("status")).toString(), QStringLiteral("paused"));
        QCOMPARE(entry.value(QLatin1String("updatedAt")).toString(),
                 QStringLiteral("2026-11-30T09:00:00.000Z"));

        // 已是最新（prompt 最新 + 表达式已全天）→ 不动
        QVERIFY(!DshProvision::upgradeManagedDigestTask(
            doc, QStringLiteral("2026-11-30T10:00:00.000Z")));

        // prompt 已最新但表达式还是旧窗口 → 只补表达式产品升级
        {
            QJsonObject exprDoc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDailyDigestSchedule(
                exprDoc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            QJsonObject exprEntry = exprDoc.value(QLatin1String("tables"))
                                        .toObject()
                                        .value(QLatin1String("tasks"))
                                        .toObject()
                                        .value(QStringLiteral("goodybox-daily-digest"))
                                        .toObject();
            QJsonObject exprRecord = exprEntry.value(QLatin1String("record")).toObject();
            exprRecord.insert(QLatin1String("expression"), QStringLiteral("0 9-21 * * *"));
            exprEntry.insert(QLatin1String("record"), exprRecord);
            QJsonObject exprTables = exprDoc.value(QLatin1String("tables")).toObject();
            QJsonObject exprTasks = exprTables.value(QLatin1String("tasks")).toObject();
            exprTasks.insert(QStringLiteral("goodybox-daily-digest"), exprEntry);
            exprTables.insert(QLatin1String("tasks"), exprTasks);
            exprDoc.insert(QLatin1String("tables"), exprTables);
            QVERIFY(DshProvision::upgradeManagedDigestTask(
                exprDoc, QStringLiteral("2026-11-30T10:00:00.000Z")));
            QCOMPARE(exprDoc.value(QLatin1String("tables"))
                         .toObject()
                         .value(QLatin1String("tasks"))
                         .toObject()
                         .value(QStringLiteral("goodybox-daily-digest"))
                         .toObject()
                         .value(QLatin1String("record"))
                         .toObject()
                         .value(QLatin1String("expression"))
                         .toString(),
                     QStringLiteral("0 * * * *"));
        }

        // T-099：被桌面端钉死的 session target（首跑后 new_once 落定态）+
        // prompt 认得 → target 一并升到 new
        {
            QJsonObject pinDoc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDailyDigestSchedule(
                pinDoc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            QJsonObject pinEntry = pinDoc.value(QLatin1String("tables"))
                                       .toObject()
                                       .value(QLatin1String("tasks"))
                                       .toObject()
                                       .value(QStringLiteral("goodybox-daily-digest"))
                                       .toObject();
            pinEntry.insert(QLatin1String("target"),
                            QJsonObject{{QLatin1String("kind"), QStringLiteral("session")},
                                        {QLatin1String("sessionId"),
                                         QStringLiteral("session-schedule-deadbeef")}});
            QJsonObject pinTables = pinDoc.value(QLatin1String("tables")).toObject();
            QJsonObject pinTasks = pinTables.value(QLatin1String("tasks")).toObject();
            pinTasks.insert(QStringLiteral("goodybox-daily-digest"), pinEntry);
            pinTables.insert(QLatin1String("tasks"), pinTasks);
            pinDoc.insert(QLatin1String("tables"), pinTables);
            QVERIFY(DshProvision::upgradeManagedDigestTask(
                pinDoc, QStringLiteral("2026-11-30T11:00:00.000Z")));
            const QJsonObject pinnedTarget =
                pinDoc.value(QLatin1String("tables"))
                    .toObject()
                    .value(QLatin1String("tasks"))
                    .toObject()
                    .value(QStringLiteral("goodybox-daily-digest"))
                    .toObject()
                    .value(QLatin1String("target"))
                    .toObject();
            QCOMPARE(pinnedTarget.value(QLatin1String("kind")).toString(),
                     QStringLiteral("new"));
            QVERIFY(pinnedTarget.value(QLatin1String("create"))
                        .toObject()
                        .value(QLatin1String("cwd"))
                        .toString()
                        .endsWith(QStringLiteral("/dsh-workspace")));
        }

        // 用户改造（保留预置字样但改写其余）→ 不动
        QJsonObject userDoc = DshProvision::scheduleRegistrySkeleton();
        QVERIFY(DshProvision::injectDailyDigestSchedule(
            userDoc, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
        QJsonObject userEntry = userDoc.value(QLatin1String("tables"))
                                    .toObject()
                                    .value(QLatin1String("tasks"))
                                    .toObject()
                                    .value(QStringLiteral("goodybox-daily-digest"))
                                    .toObject();
        QJsonObject userRecord = userEntry.value(QLatin1String("record")).toObject();
        userRecord.insert(QLatin1String("prompt"),
                          DshProvision::schedulePrompt() + QStringLiteral("\n追加我自己的要求。"));
        userEntry.insert(QLatin1String("record"), userRecord);
        QJsonObject userTables = userDoc.value(QLatin1String("tables")).toObject();
        QJsonObject userTasks = userTables.value(QLatin1String("tasks")).toObject();
        userTasks.insert(QStringLiteral("goodybox-daily-digest"), userEntry);
        userTables.insert(QLatin1String("tasks"), userTasks);
        userDoc.insert(QLatin1String("tables"), userTables);
        QVERIFY(!DshProvision::upgradeManagedDigestTask(
            userDoc, QStringLiteral("2026-11-30T10:00:00.000Z")));

        // 任务被用户删除 → 不复活
        QJsonObject noTask{{QLatin1String("unit"),
                            QJsonObject{{QLatin1String("name"), QStringLiteral("schedule")},
                                        {QLatin1String("version"), 2}}}};
        QVERIFY(!DshProvision::upgradeManagedDigestTask(
            noTask, QStringLiteral("2026-11-30T10:00:00.000Z")));
    }

    void dsh_provision_templates()
    {
        // D4：模板唯一归属 DshProvision——托管标记单一来源、prompt 含
        // 预置字样与日报工具约定、patch 条目与 mcp-manager 形态一致
        QVERIFY(DshProvision::agentsBaseline().contains(DshProvision::agentsManagedMark()));
        QVERIFY(DshProvision::schedulePrompt().contains(QStringLiteral("GoodyBox 预置")));
        QVERIFY(DshProvision::schedulePrompt().contains(
            QStringLiteral("goodybox_write_daily_digest")));
        QVERIFY(DshProvision::schedulePrompt().contains(
            QStringLiteral("goodybox_activity_daily")));
        const QString entry = DshProvision::mcpPatchEntry(
            QStringLiteral("C:/x/goodybox_mcp_server.exe"));
        QVERIFY(entry.contains(QStringLiteral("- id: mcp-manager")));
        QVERIFY(entry.contains(QStringLiteral("transport: stdio")));
        QVERIFY(entry.contains(QStringLiteral("C:/x/goodybox_mcp_server.exe")));
        // T-089：月报探查/待办自动管理 prompt 模板口径
        QVERIFY(DshProvision::monthlyProbePrompt().contains(
            QStringLiteral("goodybox_read_monthly_digest")));
        QVERIFY(DshProvision::monthlyProbePrompt().contains(QStringLiteral("本日之前")));
        QVERIFY(DshProvision::todoAutoManagePrompt().contains(
            QStringLiteral("goodybox_todo_add")));
        QVERIFY(DshProvision::todoAutoManagePrompt().contains(
            QStringLiteral("goodybox_todo_complete")));
        // T-095：标题 ≤10 汉字 + desc 简介口径（基线/待办 prompt，随卡片化
        // 改版；25 字旧纪律已退役）
        QVERIFY(DshProvision::agentsBaseline().contains(
            QStringLiteral("10 个汉字")));
        QVERIFY(DshProvision::agentsBaseline().contains(
            QStringLiteral("desc 简介")));
        QVERIFY(DshProvision::todoAutoManagePrompt().contains(
            QStringLiteral("≤10 个汉字")));
        QVERIFY(DshProvision::todoAutoManagePrompt().contains(
            QStringLiteral("desc 简介")));
        QVERIFY(!DshProvision::todoAutoManagePrompt().contains(
            QStringLiteral("25 个汉字")));
    }

    // ---- T-089：三条托管任务的种子注入与开关同步 ----
    void dsh_provision_schedule_sync_tasks()
    {
        // 种子：空表 + 开关开 → 三件套；开关关 → 两件（无待办任务）
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, true, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            const QJsonObject tasks = doc.value(QLatin1String("tables"))
                                          .toObject()
                                          .value(QLatin1String("tasks"))
                                          .toObject();
            QCOMPARE(tasks.count(), 3);
            QVERIFY(tasks.contains(QStringLiteral("goodybox-daily-digest")));
            QVERIFY(tasks.contains(QStringLiteral("goodybox-monthly-probe")));
            QVERIFY(tasks.contains(QStringLiteral("goodybox-todo-automanage")));
            // 月报任务固定每天 4:00
            QCOMPARE(tasks.value(QStringLiteral("goodybox-monthly-probe"))
                         .toObject()
                         .value(QLatin1String("record"))
                         .toObject()
                         .value(QLatin1String("expression"))
                         .toString(),
                     QStringLiteral("0 4 * * *"));
        }
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, false, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            QCOMPARE(doc.value(QLatin1String("tables"))
                         .toObject()
                         .value(QLatin1String("tasks"))
                         .toObject()
                         .count(),
                     2);
            // 表非空（种子已落）→ 再注入拒绝
            QVERIFY(!DshProvision::injectDefaultSchedules(
                doc, true, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
        }
        // 同步：月报首注（未种过）→ 注入；已种过且任务不在 → 不复活
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, false, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            // 模拟用户删掉月报任务（种子标记未落）
            {
                QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
                QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
                tasks.remove(QStringLiteral("goodybox-monthly-probe"));
                tables.insert(QLatin1String("tasks"), tasks);
                doc.insert(QLatin1String("tables"), tables);
            }
            QVERIFY(DshProvision::syncScheduledTasks(
                doc, false, false, QStringLiteral("2026-11-30T09:00:00.000Z")));
            QVERIFY(doc.value(QLatin1String("tables"))
                        .toObject()
                        .value(QLatin1String("tasks"))
                        .toObject()
                        .contains(QStringLiteral("goodybox-monthly-probe")));
            // 已种过（monthlySeeded=true）且任务不在 → 不复活、无变更
            {
                QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
                QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
                tasks.remove(QStringLiteral("goodybox-monthly-probe"));
                tables.insert(QLatin1String("tasks"), tasks);
                doc.insert(QLatin1String("tables"), tables);
            }
            QVERIFY(!DshProvision::syncScheduledTasks(
                doc, false, true, QStringLiteral("2026-11-30T11:00:00.000Z")));
            QVERIFY(!doc.value(QLatin1String("tables"))
                         .toObject()
                         .value(QLatin1String("tasks"))
                         .toObject()
                         .contains(QStringLiteral("goodybox-monthly-probe")));
        }
        // 同步：待办任务按开关增删（开关为唯一权威）
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, false, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            const QString nowIso = QStringLiteral("2026-11-30T09:00:00.000Z");
            // 开 → 注入
            QVERIFY(DshProvision::syncScheduledTasks(
                doc, true, true, nowIso));
            QVERIFY(doc.value(QLatin1String("tables"))
                        .toObject()
                        .value(QLatin1String("tasks"))
                        .toObject()
                        .contains(QStringLiteral("goodybox-todo-automanage")));
            // 已在且开关开 → 无变更
            QVERIFY(!DshProvision::syncScheduledTasks(
                doc, true, true, nowIso));
            // 关 → 移除
            QVERIFY(DshProvision::syncScheduledTasks(
                doc, false, true, nowIso));
            QVERIFY(!doc.value(QLatin1String("tables"))
                         .toObject()
                         .value(QLatin1String("tasks"))
                         .toObject()
                         .contains(QStringLiteral("goodybox-todo-automanage")));
            // 用户其它任务不受开关影响
            QVERIFY(doc.value(QLatin1String("tables"))
                        .toObject()
                        .value(QLatin1String("tasks"))
                        .toObject()
                        .contains(QStringLiteral("goodybox-daily-digest")));
            // 坏档不碰
            QJsonObject bad{{QLatin1String("global"), QJsonObject{}}};
            QVERIFY(!DshProvision::syncScheduledTasks(bad, true, false, nowIso));
        }
    }

    // ---- T-095：待办任务 prompt 版本化升级（25 字 → 标题 ≤10 字口径） ----
    void dsh_provision_todo_prompt_upgrade()
    {
        const QString nowIso = QStringLiteral("2026-12-01T10:00:00.000Z");
        // 旧版逐字相等 → 原位升级到最新版（status/表达式不动）
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, true, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            // 把待办任务改写回旧版 + 模拟首跑后被钉死的 session target
            //（其余任务保持最新版）
            {
                QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
                QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
                QJsonObject entry =
                    tasks.value(QStringLiteral("goodybox-todo-automanage")).toObject();
                QJsonObject record = entry.value(QLatin1String("record")).toObject();
                record.insert(QLatin1String("prompt"),
                              DshProvision::todoAutoManagePromptLegacy());
                entry.insert(QLatin1String("record"), record);
                entry.insert(QLatin1String("target"),
                             QJsonObject{{QLatin1String("kind"),
                                          QStringLiteral("session")},
                                         {QLatin1String("sessionId"),
                                          QStringLiteral("session-schedule-beef")}});
                tasks.insert(QStringLiteral("goodybox-todo-automanage"), entry);
                tables.insert(QLatin1String("tasks"), tasks);
                doc.insert(QLatin1String("tables"), tables);
            }
            QVERIFY(DshProvision::syncScheduledTasks(doc, true, true, nowIso));
            const QJsonObject entryAfter =
                doc.value(QLatin1String("tables"))
                    .toObject()
                    .value(QLatin1String("tasks"))
                    .toObject()
                    .value(QStringLiteral("goodybox-todo-automanage"))
                    .toObject();
            const QJsonObject record = entryAfter.value(QLatin1String("record")).toObject();
            QCOMPARE(record.value(QLatin1String("prompt")).toString(),
                     DshProvision::todoAutoManagePrompt());
            QCOMPARE(record.value(QLatin1String("title")).toString(),
                     QStringLiteral("GoodyBox 待办自动管理"));
            // T-099：钉死的 session target 随升级一并回到 new（每次新会话）
            QCOMPARE(entryAfter.value(QLatin1String("target"))
                         .toObject()
                         .value(QLatin1String("kind"))
                         .toString(),
                     QStringLiteral("new"));
            QVERIFY(!DshProvision::syncScheduledTasks(doc, true, true, nowIso)); // 已最新幂等
        }
        // 用户改造的 prompt → 不动、无变更
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, true, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            {
                QJsonObject tables = doc.value(QLatin1String("tables")).toObject();
                QJsonObject tasks = tables.value(QLatin1String("tasks")).toObject();
                QJsonObject entry =
                    tasks.value(QStringLiteral("goodybox-todo-automanage")).toObject();
                QJsonObject record = entry.value(QLatin1String("record")).toObject();
                record.insert(QLatin1String("prompt"),
                              QStringLiteral("用户自己改写的待办 prompt"));
                entry.insert(QLatin1String("record"), record);
                entry.insert(QLatin1String("target"),
                             QJsonObject{{QLatin1String("kind"),
                                          QStringLiteral("session")},
                                         {QLatin1String("sessionId"),
                                          QStringLiteral("session-schedule-user")}});
                tasks.insert(QStringLiteral("goodybox-todo-automanage"), entry);
                tables.insert(QLatin1String("tasks"), tasks);
                doc.insert(QLatin1String("tables"), tables);
            }
            QVERIFY(!DshProvision::syncScheduledTasks(doc, true, true, nowIso));
            const QJsonObject userEntry =
                doc.value(QLatin1String("tables"))
                    .toObject()
                    .value(QLatin1String("tasks"))
                    .toObject()
                    .value(QStringLiteral("goodybox-todo-automanage"))
                    .toObject();
            QCOMPARE(userEntry.value(QLatin1String("record"))
                         .toObject()
                         .value(QLatin1String("prompt"))
                         .toString(),
                     QStringLiteral("用户自己改写的待办 prompt"));
            // 用户改造的 target 同样不碰（托管身份以 prompt 逐字为准）
            QCOMPARE(userEntry.value(QLatin1String("target"))
                         .toObject()
                         .value(QLatin1String("sessionId"))
                         .toString(),
                     QStringLiteral("session-schedule-user"));
        }
        // 任务不存在（用户删过且开关关）→ 升级不复活
        {
            QJsonObject doc = DshProvision::scheduleRegistrySkeleton();
            QVERIFY(DshProvision::injectDefaultSchedules(
                doc, false, QDateTime(QDate(2026, 11, 30), QTime(8, 30, 0), Qt::UTC)));
            QVERIFY(!doc.value(QLatin1String("tables"))
                         .toObject()
                         .value(QLatin1String("tasks"))
                         .toObject()
                         .contains(QStringLiteral("goodybox-todo-automanage")));
            QVERIFY(!DshProvision::syncScheduledTasks(doc, false, true, nowIso));
        }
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
        QImage img(QStringLiteral("fixtures/qr_test.png"));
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

        // 持久化：同路径重新打开读到已保存值
        s.setApiBaseUrl(QStringLiteral("https://example.com/v1"));
        Settings s2(dir.filePath("test.ini"));
        QCOMPARE(s2.apiBaseUrl(), QStringLiteral("https://example.com/v1"));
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
        QCOMPARE(ChineseCalendar::festival(QDate(2026, 12, 25)), QStringLiteral("圣诞夜"));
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
    void calendar_settings_appearance()
    {
        // JSON 直解：新键往返
        {
            CalendarSettings s;
            s.appearanceTheme = QStringLiteral("cloud");
            s.appearanceOpacity = 45;
            const QJsonObject o = s.toJson();
            CalendarSettings back;
            back.fromJson(o);
            QCOMPARE(back.appearanceTheme, QStringLiteral("cloud"));
            QCOMPARE(back.appearanceOpacity, 45);
        }
        // 旧档缺键 → 默认 ink/100（观感与历史版本一致）
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{});
            QCOMPARE(back.appearanceTheme, QStringLiteral("ink"));
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 越界值 → 20–100 钳制；未知主题 id 由渲染端回退 ink（此处只验存储原样）
        {
            CalendarSettings back;
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 5},
                                      {QStringLiteral("AppearanceTheme"),
                                       QStringLiteral("sand")}});
            QCOMPARE(back.appearanceOpacity, 20);
            QCOMPARE(back.appearanceTheme, QStringLiteral("sand"));
            back.fromJson(QJsonObject{{QStringLiteral("AppearanceOpacity"), 999}});
            QCOMPARE(back.appearanceOpacity, 100);
        }
        // 落盘往返（重定向下真实读写）
        {
            QTemporaryDir dataDir;
            QVERIFY(dataDir.isValid());
            CalendarSettings::setDataDirOverride(dataDir.path());
            CalendarSettings saved;
            saved.appearanceTheme = QStringLiteral("obsidian");
            saved.appearanceOpacity = 70;
            saved.save();
            const CalendarSettings back = CalendarSettings::load();
            QCOMPARE(back.appearanceTheme, QStringLiteral("obsidian"));
            QCOMPARE(back.appearanceOpacity, 70);
            CalendarSettings::setDataDirOverride(QString());
        }
        // 主题 token 表：四套齐全 + ink 保持历史观感锚点 + 未知 id 回退 ink
        {
            const QStringList ids = calendarThemeIds();
            QCOMPARE(ids.size(), 4);
            QVERIFY(ids.contains(QStringLiteral("ink")));
            QVERIFY(ids.contains(QStringLiteral("pine")));
            QVERIFY(ids.contains(QStringLiteral("cloud")));
            QVERIFY(ids.contains(QStringLiteral("sand")));
            const CalendarThemeTokens ink = calendarThemeTokens(QStringLiteral("ink"));
            QCOMPARE(ink.panelTint, QColor(6, 6, 14));
            QCOMPARE(ink.panelTintBaseAlpha, 182);
            QCOMPARE(ink.textPrimary, QColor(246, 246, 246));
            QCOMPARE(ink.accentWarm, QColor(240, 166, 72)); // warmAccent 同值
            // 别名兼容：旧曜石 id 落到松烟
            QCOMPARE(calendarThemeTokens(QStringLiteral("obsidian")).id, QStringLiteral("pine"));
            // 浅色主题：等待态文字必须非白（白字浅底不可读）
            QVERIFY(calendarThemeTokens(QStringLiteral("cloud")).todoWaiting.lightness()
                    < 128);
            // 未知 id 回退 ink
            const CalendarThemeTokens fallback =
                calendarThemeTokens(QStringLiteral("whatever"));
            QCOMPARE(fallback.id, QStringLiteral("ink"));
            QCOMPARE(calendarThemeTokens(QStringLiteral("cloud")).id,
                     QStringLiteral("cloud"));
        }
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
        // 数据目录重定向到临时目录，绝不写真实用户数据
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
        // add：带时间与提前量 → 返回 8 位 id
        QString todoId;
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("写周报")},
                            {"time", QStringLiteral("10:00")}, {"remind_minutes", 10}}, &r));
        QVERIFY(!r.isError);
        todoId = r.payload.value(QStringLiteral("id")).toString();
        QCOMPARE(todoId.size(), 8);
        // add：全天代办（无时间）也可入
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"text", QStringLiteral("买水果")}}, &r));
        QVERIFY(!r.isError);
        // list：两条俱全，字段齐
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_list"),
                QJsonObject{{"date_start", day}, {"date_end", day}}, &r));
        QVERIFY(!r.isError);
        {
            const QJsonArray items = r.payload.value(QStringLiteral("days"))
                                         .toObject().value(day).toArray();
            QCOMPARE(items.size(), 2);
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("id")).toString(), todoId);
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("remind_minutes")).toDouble(), 10.0);
            QCOMPARE(items.at(0).toObject().value(QStringLiteral("time")).toString(),
                    QStringLiteral("10:00"));
        }
        // complete by id → done=true；再 complete 用 match 取消完成
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_complete"),
                QJsonObject{{"date", day}, {"id", todoId}}, &r));
        QVERIFY(!r.isError);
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
        // edit：改时间（10:00 → 14:00）后条目回传
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_edit"),
                QJsonObject{{"date", day}, {"id", todoId},
                            {"time", QStringLiteral("14:00")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("todo")).toObject()
                     .value(QStringLiteral("time")).toString(), QStringLiteral("14:00"));
        // delete by match
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"match", QStringLiteral("水果")}}, &r));
        QVERIFY(!r.isError);
        // 定点操作打不到的条目 → 明确报错（不静默成功）
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_delete"),
                QJsonObject{{"date", day}, {"id", QStringLiteral("zzzzzzzz")}}, &r));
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

    void mcp_domain_todo_card_fields()
    {
        // T-095：todo_add/edit 的 title/desc 增参与 todo_list 回显；旧调用方
        // （仅 text）不变
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        CalendarSettings::setDataDirOverride(dataDir.path());
        McpToolResult r;
        const QString day = QStringLiteral("2026-12-01");
        // add：title+desc → text/title 同值、desc 入库
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_todo_add"),
                QJsonObject{{"date", day}, {"title", QStringLiteral("写周报")},
                            {"desc", QStringLiteral("汇总本周进展，重点写阻塞项")}}, &r));
        QVERIFY(!r.isError);
        const QString todoId = r.payload.value(QStringLiteral("id")).toString();
        QCOMPARE(todoId.size(), 8);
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
        // edit：title 与 text 同值刷新；desc 传空串 = 清除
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
};


QTEST_MAIN(DomainTests)
#include "domain_tests.moc"
