#include "McpTools.h"

#include <QDateTime>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>

#include <functional>

namespace goodybox {

namespace {

constexpr int kMaxLinesCap = 200;      // 单流行数上限（防上下文爆炸；批 2 收紧自 500）
constexpr int kLineCharCap = 400;      // 单行截断（防刷屏；批 2 收紧自 2000）
constexpr int kStreamBudgetChars = 20'000; // 单流总量预算（批 2）：超了停并标 truncated

QJsonObject err(const QString &message)
{
    return QJsonObject{{"ok", false}, {"error", message}};
}

// 日期参数校验（防路径穿越：date 原样拼进目录名）
bool validDate(const QString &date)
{
    return QRegularExpression(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}$"))
        .match(date)
        .hasMatch();
}

} // namespace

QJsonArray mcpToolDescriptors()
{
    return mcpToolDescriptors(QString());
}

const char *coreToolModule(const QString &name)
{
    if (name == QLatin1String("goodybox_activity_daily"))
        return "activity";
    if (name == QLatin1String("goodybox_digest_write_daily")
        || name == QLatin1String("goodybox_digest_read_daily")
        || name == QLatin1String("goodybox_digest_write_monthly")
        || name == QLatin1String("goodybox_digest_read_monthly"))
        return "digest";
    if (name == QLatin1String("goodybox_capture_screenshot")
        || name == QLatin1String("goodybox_capture_ocr_image"))
        return "capture";
    return nullptr;
}

QJsonArray mcpToolDescriptors(const QString &moduleId)
{
    // 嵌套 schema 用命名局部量构建（MSVC 对深层大括号初始化列表易炸 C2440）
    const auto strProp = [](const QString &desc) {
        return QJsonObject{{"type", QStringLiteral("string")}, {"description", desc}};
    };
    const auto intProp = [](const QString &desc) {
        return QJsonObject{{"type", QStringLiteral("integer")}, {"description", desc}};
    };
    const auto objectSchema = [](const QJsonObject &props) {
        return QJsonObject{{"type", QStringLiteral("object")},
                           {"properties", props}};
    };
    const auto tool = [](const QString &name, const QString &description,
                         const QJsonObject &schema) {
        return QJsonObject{{"name", name},
                           {"description", description},
                           {"inputSchema", schema}};
    };

    QJsonObject activityProps;
    activityProps.insert(QStringLiteral("date"),
                         strProp(QStringLiteral("日期 YYYY-MM-DD，默认今天")));
    activityProps.insert(QStringLiteral("since"),
                         strProp(QStringLiteral("可选：只取该时刻之后的记录（YYYY-MM-DD HH:mm），"
                                              "返回其中最近的 max_lines 条。写日报请传 since 只取增量")));
    activityProps.insert(QStringLiteral("stream"),
                         strProp(QStringLiteral("timeline/keys/textlog/ocrtext/clipboard/all，默认 all")));
    activityProps.insert(QStringLiteral("max_lines"),
                         intProp(QStringLiteral("每流最多行数，默认 60，上限 200")));

    QJsonObject writeDailyProps;
    writeDailyProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));
    writeDailyProps.insert(QStringLiteral("markdown"),
                           strProp(QStringLiteral("日报正文（Markdown）")));

    QJsonObject readDailyProps;
    readDailyProps.insert(QStringLiteral("date"), strProp(QStringLiteral("日期 YYYY-MM-DD")));

    QJsonObject writeMonthlyProps;
    writeMonthlyProps.insert(QStringLiteral("year"), intProp(QStringLiteral("四位年份，默认当前年")));
    writeMonthlyProps.insert(QStringLiteral("month"), intProp(QStringLiteral("1-12，默认当前月")));
    writeMonthlyProps.insert(QStringLiteral("markdown"), strProp(QStringLiteral("月报正文（Markdown）")));

    QJsonObject readMonthlyProps;
    readMonthlyProps.insert(QStringLiteral("year"), intProp(QStringLiteral("四位年份，默认当前年")));
    readMonthlyProps.insert(QStringLiteral("month"), intProp(QStringLiteral("1-12，默认当前月")));

    QJsonObject ocrImageProps;
    ocrImageProps.insert(QStringLiteral("image_path"),
                         strProp(QStringLiteral("本地图片绝对路径")));

    QJsonArray tools;
    tools += tool(
        QStringLiteral("goodybox_activity_daily"),
        QStringLiteral("读取本机活动监控日志（只存本机）：timeline（窗口时间线，含活跃秒数/键入/"
                       "点击）、keys（键入文本历史流）、textlog（文本镜像，拼音→汉字 replace 全程）、"
                       "ocrtext（中文上屏识别）、clipboard（剪贴板记录）。"
                       "回答「今天干了什么」或写日报时用本工具取数。"
                       "stream 传 all 一次取全部（默认）。写日报请传 since 只取增量，"
                       "不要重复读全天数据。"),
        objectSchema(activityProps));
    // T-120 拆分改名：write/read_daily|monthly_digest → goodybox_digest_*（摘要模块；
    // 旧名经 mcpNormalizeToolName 别名兼容，CRON 提示词已同步换新名）
    tools += tool(
        QStringLiteral("goodybox_digest_write_daily"),
        QStringLiteral("写入指定日期的「本日工作记录」（Markdown）。这是 GoodyBox "
                       "桌面日历摘要链路的约定路径：写完后日历面板对应日期格会出现摘要链接。"
                       "日报任务成文后必须经本工具落盘。"),
        objectSchema(writeDailyProps));
    tools += tool(
        QStringLiteral("goodybox_digest_read_daily"),
        QStringLiteral("读取指定日期的「本日工作记录」内容（月报汇总时逐日取数用）。"),
        objectSchema(readDailyProps));
    tools += tool(
        QStringLiteral("goodybox_digest_write_monthly"),
        QStringLiteral("写入指定月份的工作月报（Markdown，滚动更新当月）。"
                       "月报链接展示在桌面日历左上角。"),
        objectSchema(writeMonthlyProps));
    tools += tool(
        QStringLiteral("goodybox_digest_read_monthly"),
        QStringLiteral("读取指定月份的工作月报内容。"),
        objectSchema(readMonthlyProps));
    tools += tool(
        QStringLiteral("goodybox_capture_screenshot"),
        QStringLiteral("截取当前屏幕（整虚拟桌面拼图），PNG 存临时目录并返回路径。"
                       "用户要求「看看我的屏幕」或结合 OCR 读取屏幕文字时用。"),
        objectSchema(QJsonObject{}));
    tools += tool(
        QStringLiteral("goodybox_capture_ocr_image"),
        QStringLiteral("对本地图片做离线 OCR（RapidOCR），返回识别文本。"
                       "常与 goodybox_capture_screenshot 组合使用：先截图取路径，"
                       "再用本工具读屏幕文字。"),
        objectSchema(ocrImageProps));

    // T-120 拆分：moduleId 非空时只保留该模块的核心工具（id 空 = 全量，单测沿用）
    if (!moduleId.isEmpty()) {
        QJsonArray scoped;
        for (const QJsonValue &t : tools) {
            const QJsonObject o = t.toObject();
            const char *mod = coreToolModule(o.value(QStringLiteral("name")).toString());
            if (mod && moduleId == QLatin1String(mod))
                scoped.append(o);
        }
        return scoped;
    }
    return tools;
}

// 行时刻提取（批 2 时间窗）：ts > end > start（epoch ms 数字）；
// 都没有返回 false（调用方在 since 过滤下跳过该行）
bool activityRowTimeMs(const QJsonObject &row, qint64 *outMs)
{
    const char *keys[] = {"ts", "end", "start"};
    for (const char *k : keys) {
        const QJsonValue v = row.value(QLatin1String(k));
        if (v.isDouble()) {
            *outMs = static_cast<qint64>(v.toDouble());
            return true;
        }
    }
    return false;
}

McpToolResult runActivityDaily(const QString &monitorBaseDir, const QJsonObject &args)
{
    const QString date = args.value(QStringLiteral("date")).toString();
    const QString dateArg =
        date.isEmpty() ? QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")) : date;
    if (!validDate(dateArg))
        return {err(QStringLiteral("日期格式应为 YYYY-MM-DD")), true};

    const QString stream = args.value(QStringLiteral("stream")).toString(QStringLiteral("all"));
    QStringList streams;
    if (stream == QLatin1String("all")) {
        // 流顺序（T-127 批 2）：keys 最不值钱放最后——总量预算先掐它
        streams << QStringLiteral("timeline") << QStringLiteral("textlog")
                << QStringLiteral("ocrtext") << QStringLiteral("clipboard")
                << QStringLiteral("keys");
    } else if (QStringList{QStringLiteral("timeline"), QStringLiteral("keys"),
                         QStringLiteral("textlog"), QStringLiteral("ocrtext"),
                         QStringLiteral("clipboard")}
                 .contains(stream)) {
        streams << stream;
    } else {
        return {err(QStringLiteral("stream 仅支持 timeline/keys/textlog/ocrtext/clipboard/all")),
                true};
    }

    // since（可选，批 2）：只保留该时刻之后的记录，取最近 max_lines 条
    //（尾部语义——旧口径读文件头对增量任务等于失明，P-121）
    qint64 sinceMs = 0;
    bool hasSince = false;
    const QString since = args.value(QStringLiteral("since")).toString();
    if (!since.isEmpty()) {
        const QDateTime t =
            QDateTime::fromString(since, QStringLiteral("yyyy-MM-dd HH:mm"));
        if (!t.isValid())
            return {err(QStringLiteral("since 格式应为 YYYY-MM-DD HH:mm")), true};
        sinceMs = t.toMSecsSinceEpoch();
        hasSince = true;
    }
    const int maxLines = qBound(1, args.value(QStringLiteral("max_lines")).toInt(60), kMaxLinesCap);

    QJsonObject result{{"ok", true}, {"date", dateArg}};
    if (hasSince)
        result.insert(QStringLiteral("since"), since);
    QJsonObject perStream;
    for (const QString &s : streams) {
        QFile f(monitorBaseDir + QLatin1Char('/') + dateArg + QLatin1Char('/') + s
                + QStringLiteral(".jsonl"));
        // (timeMs, text)；hasSince=false 时 timeMs 无效（不参与过滤与 ts 回显）
        struct Row
        {
            qint64 timeMs = 0;
            bool timed = false;
            QString text;
        };
        QVector<Row> kept;
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!f.atEnd()) {
                const QByteArray raw = f.readLine().trimmed();
                if (raw.isEmpty())
                    continue;
                Row row;
                row.text = QString::fromUtf8(raw.left(kLineCharCap));
                if (hasSince) {
                    const QJsonObject o =
                        QJsonDocument::fromJson(raw).object();
                    qint64 t = 0;
                    if (!activityRowTimeMs(o, &t) || t <= sinceMs)
                        continue; // 无时刻或早于 since → 跳过（增量窗口外）
                    row.timeMs = t;
                    row.timed = true;
                }
                kept.append(row);
            }
        }
        bool truncated = false;
        // 尾部语义：只留最近 max_lines 条
        if (kept.size() > maxLines) {
            kept = kept.mid(kept.size() - maxLines);
            truncated = true;
        }
        // 单流总量预算：从最新往回保留，预算外掐掉最早的（keys 流兜底）
        qsizetype startIdx = 0;
        qsizetype budget = kStreamBudgetChars;
        for (qsizetype i = kept.size() - 1; i >= 0; --i) {
            const qsizetype len = kept.at(i).text.size();
            if (budget - len < 0 && i < kept.size() - 1) {
                startIdx = i + 1;
                truncated = true;
                break;
            }
            budget -= len;
        }
        const QVector<Row> rows = kept.mid(startIdx);
        QJsonArray lines;
        for (const Row &r : rows)
            lines.append(r.text);
        const auto tsOf = [&rows](qsizetype idx) -> QJsonValue {
            if (idx < 0 || idx >= rows.size() || !rows.at(idx).timed)
                return QJsonValue();
            return QDateTime::fromMSecsSinceEpoch(rows.at(idx).timeMs)
                .toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        };
        QJsonObject streamOut{{"lines", lines},
                              {"count", static_cast<int>(rows.size())},
                              {"truncated", truncated}};
        streamOut.insert(QStringLiteral("first_ts"), tsOf(0));
        streamOut.insert(QStringLiteral("last_ts"), tsOf(rows.size() - 1));
        perStream.insert(s, streamOut);
    }
    result.insert(QStringLiteral("streams"), perStream);
    return {result, false};
}

McpToolResult runWriteDailyDigest(const QString &dshBaseDir, const QJsonObject &args)
{
    const QString date = args.value(QStringLiteral("date")).toString();
    if (!validDate(date))
        return {err(QStringLiteral("日期格式应为 YYYY-MM-DD")), true};
    const QString markdown = args.value(QStringLiteral("markdown")).toString();
    if (markdown.trimmed().isEmpty())
        return {err(QStringLiteral("markdown 不能为空")), true};
    QDir dir(dshBaseDir + QStringLiteral("/daily"));
    if (!dir.mkpath(QStringLiteral(".")))
        return {err(QStringLiteral("目录创建失败：%1").arg(dir.absolutePath())), true};
    QFile f(dir.filePath(date + QStringLiteral(".md")));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return {err(QStringLiteral("写入失败：%1").arg(f.errorString())), true};
    f.write(markdown.toUtf8());
    return {QJsonObject{{"ok", true},
                        {"path", f.fileName()},
                        {"note", QStringLiteral("日报已落盘，桌面日历该日期格将出现摘要链接")}},
            false};
}

McpToolResult runReadDailyDigest(const QString &dshBaseDir, const QJsonObject &args)
{
    const QString date = args.value(QStringLiteral("date")).toString();
    if (!validDate(date))
        return {err(QStringLiteral("日期格式应为 YYYY-MM-DD")), true};
    QFile f(dshBaseDir + QStringLiteral("/daily/") + date + QStringLiteral(".md"));
    if (!f.exists())
        return {QJsonObject{{"ok", true}, {"exists", false},
                            {"note", QStringLiteral("该日期尚无日报")}},
                false};
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {err(QStringLiteral("读取失败：%1").arg(f.errorString())), true};
    return {QJsonObject{{"ok", true}, {"exists", true},
                        {"markdown", QString::fromUtf8(f.readAll())}},
            false};
}

McpToolResult runWriteMonthlyDigest(const QString &dshBaseDir, const QJsonObject &args)
{
    const QDate today = QDate::currentDate();
    const int year = args.value(QStringLiteral("year")).toInt(today.year());
    const int month = args.value(QStringLiteral("month")).toInt(today.month());
    if (month < 1 || month > 12 || year < 2000 || year > 2999)
        return {err(QStringLiteral("year/month 取值非法")), true};
    const QString markdown = args.value(QStringLiteral("markdown")).toString();
    if (markdown.trimmed().isEmpty())
        return {err(QStringLiteral("markdown 不能为空")), true};
    QDir dir(dshBaseDir + QStringLiteral("/monthly"));
    if (!dir.mkpath(QStringLiteral(".")))
        return {err(QStringLiteral("目录创建失败：%1").arg(dir.absolutePath())), true};
    QFile f(dir.filePath(QString::number(year) + QStringLiteral("-")
                         + QString::number(month) + QStringLiteral(".md")));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return {err(QStringLiteral("写入失败：%1").arg(f.errorString())), true};
    f.write(markdown.toUtf8());
    return {QJsonObject{{"ok", true},
                        {"path", f.fileName()},
                        {"note", QStringLiteral("月报已落盘，桌面日历左上角月报链接将更新")}},
            false};
}

McpToolResult runReadMonthlyDigest(const QString &dshBaseDir, const QJsonObject &args)
{
    const QDate today = QDate::currentDate();
    const int year = args.value(QStringLiteral("year")).toInt(today.year());
    const int month = args.value(QStringLiteral("month")).toInt(today.month());
    if (month < 1 || month > 12 || year < 2000 || year > 2999)
        return {err(QStringLiteral("year/month 取值非法")), true};
    QFile f(dshBaseDir + QStringLiteral("/monthly/") + QString::number(year)
            + QStringLiteral("-") + QString::number(month) + QStringLiteral(".md"));
    if (!f.exists())
        return {QJsonObject{{"ok", true}, {"exists", false},
                            {"note", QStringLiteral("该月份尚无月报")}},
                false};
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {err(QStringLiteral("读取失败：%1").arg(f.errorString())), true};
    return {QJsonObject{{"ok", true}, {"exists", true},
                        {"markdown", QString::fromUtf8(f.readAll())}},
            false};
}

int pruneMcpCaptureTempPngs(const QString &dir, int keep)
{
    // 名字内嵌 13 位毫秒时间戳（runCaptureScreenshot 的命名口径），字典序即
    // 时间序，按名升序 = 由旧到新
    const QStringList names = QDir(dir).entryList(
        QStringList{QStringLiteral("goodybox_mcp_capture_*.png")},
        QDir::Files, QDir::Name);
    const int excess = names.size() - qMax(0, keep);
    int removed = 0;
    // 只删超额的最旧部分；remove 失败不计成功也不中断（下次截图再试，
    // 不因单张文件被占用而放弃整轮清理）
    for (int i = 0; i < excess; ++i) {
        if (QFile::remove(QDir(dir).filePath(names.at(i))))
            ++removed;
    }
    return removed;
}

McpToolResult runCaptureScreenshot(const QJsonObject &args)
{
    Q_UNUSED(args);
    // 整虚拟桌面拼图：各屏 grabWindow 后按屏几何偏移贴入画布（T-066 教训：
    // 多屏拼接必须以虚拟桌面坐标为基准，ImageGrab all_screens 同理）
    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty())
        return {err(QStringLiteral("无可用屏幕")), true};
    QRect virtualGeo = screens.first()->geometry();
    for (const QScreen *s : screens)
        virtualGeo = virtualGeo.united(s->geometry());
    QImage canvas(virtualGeo.size(), QImage::Format_RGB32);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    for (QScreen *s : screens) { // grabWindow 非 const 成员，须可变遍历
        const QPixmap pm = s->grabWindow(0); // 全屏
        painter.drawPixmap(s->geometry().topLeft() - virtualGeo.topLeft(), pm);
    }
    painter.end();
    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    // 防高频调用累积 GB 级临时残留：落盘前先清理超出保留上限的最旧截图
    pruneMcpCaptureTempPngs(tempRoot, 10);
    const QString path = tempRoot + QStringLiteral("/goodybox_mcp_capture_%1.png")
                               .arg(QDateTime::currentMSecsSinceEpoch());
    if (!canvas.save(path, "PNG"))
        return {err(QStringLiteral("PNG 保存失败")), true};
    return {QJsonObject{{"ok", true},
                        {"path", path},
                        {"width", canvas.width()},
                        {"height", canvas.height()},
                        {"note", QStringLiteral("已截取整虚拟桌面；可用本机工具打开或对路径做 OCR")}},
            false};
}

bool mcpHandleFrame(const QString &line, const QJsonArray &tools,
                    const std::function<QJsonObject(const QString &name,
                                                    const QJsonObject &args,
                                                    bool *isError)> &onCall,
                    QByteArray *lineOut, const QString &serverName)
{
    // 应答封包（原 main.cpp sendResult/sendError 移入）：jsonrpc 包装 +
    // Compact 序列化。Compact 不带换行，补换行由调用方 writeLine 统一做
    const auto reply = [lineOut](const QJsonValue &id, const QJsonObject &result) {
        QJsonObject r{{"jsonrpc", QStringLiteral("2.0")}, {"id", id}, {"result", result}};
        *lineOut = QJsonDocument(r).toJson(QJsonDocument::Compact);
        return true;
    };
    const auto replyError = [lineOut](const QJsonValue &id, int code,
                                      const QString &message) {
        QJsonObject r{{"jsonrpc", QStringLiteral("2.0")},
                      {"id", id},
                      {"error", QJsonObject{{"code", code}, {"message", message}}}};
        *lineOut = QJsonDocument(r).toJson(QJsonDocument::Compact);
        return true;
    };

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &parseError);
    if (doc.isNull() || !doc.isObject()) {
        if (!line.trimmed().isEmpty())
            return replyError(QJsonValue(), -32700, // 解析错误：id 恒 null（MCP 规范）
                              QStringLiteral("JSON 解析失败：%1").arg(parseError.errorString()));
        return false; // 空行/纯空白：静默
    }
    const QJsonObject req = doc.object();
    const QString method = req.value(QStringLiteral("method")).toString();
    const QJsonValue id = req.value(QStringLiteral("id"));
    const bool isNotification = id.isUndefined();
    const QJsonObject params = req.value(QStringLiteral("params")).toObject();

    if (method == QLatin1String("initialize")) {
        const QString requested =
            params.value(QStringLiteral("protocolVersion")).toString();
        // 深层嵌套走 insert（MSVC 大括号初始化列表炸 C2440，McpTools 同教训）
        QJsonObject serverInfo;
        serverInfo.insert(QStringLiteral("name"), serverName);
        // 版本取编译期注入（与 core/UpdateChecker 同源，随 PROJECT_VERSION 走），不写死
        serverInfo.insert(QStringLiteral("version"), QStringLiteral(GOODYBOX_VERSION));
        QJsonObject capabilities;
        capabilities.insert(QStringLiteral("tools"), QJsonObject{});
        QJsonObject result;
        result.insert(QStringLiteral("protocolVersion"),
                      requested.isEmpty() ? QStringLiteral("2025-06-18") : requested);
        result.insert(QStringLiteral("capabilities"), capabilities);
        result.insert(QStringLiteral("serverInfo"), serverInfo);
        return reply(id, result);
    }
    if (method.startsWith(QLatin1String("notifications/")))
        return false; // 通知无应答（initialize 先于本判断的现行顺序保持不变）
    if (method == QLatin1String("ping"))
        return reply(id, QJsonObject{});
    if (method == QLatin1String("tools/list"))
        return reply(id, QJsonObject{{"tools", tools}});
    if (method == QLatin1String("tools/call")) {
        const QString name = params.value(QStringLiteral("name")).toString();
        const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();
        bool isError = false;
        const QJsonObject payload = onCall(name, args, &isError);
        // 深层嵌套走 insert（MSVC 大括号初始化列表炸 C2440，原实现同教训）
        QJsonObject contentBlock;
        contentBlock.insert(QStringLiteral("type"), QStringLiteral("text"));
        contentBlock.insert(QStringLiteral("text"),
                            QString::fromUtf8(QJsonDocument(payload).toJson(
                                QJsonDocument::Compact)));
        QJsonArray content;
        content.append(contentBlock);
        QJsonObject result;
        result.insert(QStringLiteral("content"), content);
        result.insert(QStringLiteral("isError"), isError);
        return reply(id, result);
    }
    if (!isNotification)
        return replyError(id, -32601, QStringLiteral("未知方法：%1").arg(method));
    return false; // 未知通知：静默
}

} // namespace goodybox
