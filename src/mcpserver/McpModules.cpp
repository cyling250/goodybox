// ============================================================
// McpModules 实现：模块目录 + 旧名归一 + 模块 server 公共 stdio 泵
//（原 goodybox_mcp_server main.cpp 主体，T-120 拆分参数化为按模块装配）
// ============================================================

#include "McpModules.h"

#include "McpTools.h"

#include "core/ocr/RapidOcrService.h"
#include "core/paths/Paths.h"

#include <QGuiApplication>
#include <QEventLoop>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QStringList>
#include <QTimer>

#include <atomic>
#include <iostream>
#include <string>
#include <thread>

namespace goodybox {

namespace {

// 模块目录（title/exeName 与 gah/src/mcp/modules.ts 镜像，两处同步改）
const QVector<McpModuleSpec> &moduleCatalog()
{
    static const QVector<McpModuleSpec> specs = {
        {"calendar", "日历",     "goodybox_mcp_calendar.exe"},
        {"todo",     "代办",     "goodybox_mcp_todo.exe"},
        {"activity", "活动监控", "goodybox_mcp_activity.exe"},
        {"box",      "收纳盒",   "goodybox_mcp_box.exe"},
        {"translate", "翻译",    "goodybox_mcp_translate.exe"},
        {"system",   "系统设置", "goodybox_mcp_system.exe"},
        {"capture",  "截图识别", "goodybox_mcp_capture.exe"},
        {"search",   "全局搜索", "goodybox_mcp_search.exe"},
        {"digest",   "摘要",     "goodybox_mcp_digest.exe"},
    };
    return specs;
}

QMutex g_stdoutMutex;

void writeLine(const QByteArray &line)
{
    QMutexLocker locker(&g_stdoutMutex);
    std::cout << line.constData() << "\n";
    std::cout.flush();
}

QJsonObject wrapPayload(const goodybox::McpToolResult &result, bool *isError)
{
    *isError = result.isError;
    return result.payload;
}

} // namespace

const QVector<McpModuleSpec> &mcpModuleSpecs()
{
    return moduleCatalog();
}

const McpModuleSpec *mcpModuleSpec(const QString &id)
{
    for (const McpModuleSpec &s : moduleCatalog()) {
        if (id == QLatin1String(s.id))
            return &s;
    }
    return nullptr;
}

QString mcpNormalizeToolName(const QString &name)
{
    if (name == QLatin1String("goodybox_write_daily_digest"))
        return QStringLiteral("goodybox_digest_write_daily");
    if (name == QLatin1String("goodybox_read_daily_digest"))
        return QStringLiteral("goodybox_digest_read_daily");
    if (name == QLatin1String("goodybox_write_monthly_digest"))
        return QStringLiteral("goodybox_digest_write_monthly");
    if (name == QLatin1String("goodybox_read_monthly_digest"))
        return QStringLiteral("goodybox_digest_read_monthly");
    if (name == QLatin1String("goodybox_ocr_image"))
        return QStringLiteral("goodybox_capture_ocr_image");
    return name;
}

int runMcpServerModule(const char *moduleIdRaw, int argc, char *argv[])
{
    // 模块 id 由薄入口运行时传入（GOODYBOX_MCP_MODULE 宏在 exe 的
    // module_main.cpp 编译单元生效），启动期自检防呆
    const QString moduleId = QString::fromLatin1(moduleIdRaw ? moduleIdRaw : "");
    const McpModuleSpec *spec = mcpModuleSpec(moduleId);
    if (!spec) {
        std::cerr << "goodybox mcp: unknown module '" << qUtf8Printable(moduleId)
                  << "'\n";
        return 2;
    }

    // QGuiApplication（非 Core）：capture 模块 goodybox_capture_screenshot 需要
    // QScreen；应用名与主程序同口径（AppLocalDataLocation = %LOCALAPPDATA%/
    // GoodyBox/GoodyBox）。全模块统一用 QGuiApplication（行为零分叉）
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("GoodyBox"));
    QCoreApplication::setOrganizationName(QStringLiteral("GoodyBox"));

    // OCR 引擎只随 capture 模块装配（RapidOcr-json 子进程冷启动有成本，
    // 其余 8 模块不付这份代价）
    const bool needsOcr = moduleId == QLatin1String("capture");
    goodybox::RapidOcrService ocr(&app);
    std::atomic<bool> closed{false};

    // 工具分发（tools/call）：纯文件工具走 McpTools 同步实现，OCR 走异步等待。
    // 旧名经 mcpNormalizeToolName 归一（旧档会话缓存里的改名前工具仍可用）
    auto dispatchTool = [&](const QString &rawName, const QJsonObject &args,
                            bool *isError) -> QJsonObject {
        using namespace goodybox;
        const QString name = mcpNormalizeToolName(rawName);
        const QString dataRoot = Paths::dataRoot();
        *isError = false;
        // 域工具优先（单表注册表全量查表——未在 tools/list 暴露的他模块工具
        // 不可见但可受理，与合并版 server 行为一致，不做二次隔离）
        {
            goodybox::McpToolResult domainResult;
            if (runDomainTool(Paths::monitorDir(), dataRoot, name, args,
                              &domainResult))
                return wrapPayload(domainResult, isError);
        }
        if (name == QLatin1String("goodybox_activity_daily"))
            return wrapPayload(runActivityDaily(Paths::monitorDir(), args), isError);
        if (name == QLatin1String("goodybox_digest_write_daily"))
            return wrapPayload(
                runWriteDailyDigest(Paths::digestDir(), args), isError);
        if (name == QLatin1String("goodybox_digest_read_daily"))
            return wrapPayload(
                runReadDailyDigest(Paths::digestDir(), args), isError);
        if (name == QLatin1String("goodybox_digest_write_monthly"))
            return wrapPayload(
                runWriteMonthlyDigest(Paths::digestDir(), args), isError);
        if (name == QLatin1String("goodybox_digest_read_monthly"))
            return wrapPayload(
                runReadMonthlyDigest(Paths::digestDir(), args), isError);
        if (name == QLatin1String("goodybox_capture_screenshot"))
            return wrapPayload(runCaptureScreenshot(args), isError);

        if (name == QLatin1String("goodybox_capture_ocr_image")) {
            if (!needsOcr)
                return QJsonObject{{"ok", false},
                                   {"error", QStringLiteral("本 server 未装配 OCR 引擎"
                                                            "（goodybox_mcp_capture 才提供）")}};
            const QString path = args.value(QStringLiteral("image_path")).toString();
            QImage image(path);
            if (image.isNull())
                return QJsonObject{{"ok", false},
                                   {"error", QStringLiteral("图片加载失败：%1").arg(path)}};
            if (!ocr.available())
                return QJsonObject{{"ok", false},
                                   {"error",
                                    QStringLiteral("OCR 引擎不可用（RapidOCR-json 缺失）")}};
            QVector<goodybox::OcrBox> boxes;
            QString failure;
            bool timedOut = false;
            QEventLoop loop;
            QTimer::singleShot(120000, &loop, [&] { // 冷启动余量看门狗
                timedOut = true; // 触发即置标志：超时不能伪装成「识别成功但无文字」
                loop.quit();
            });
            QObject::connect(&ocr, &goodybox::RapidOcrService::ocrBoxesFinished, &loop,
                             [&](bool ok, const QVector<goodybox::OcrBox> &b,
                                 const QString &err) {
                                 boxes = b;
                                 failure = err;
                                 loop.quit();
                             });
            ocr.recognizeBoxes(image);
            loop.exec();
            if (timedOut) {
                *isError = true;
                return QJsonObject{{"ok", false},
                                   {"error", QStringLiteral("OCR 引擎 120 秒超时")}};
            }
            if (!failure.isEmpty())
                return QJsonObject{{"ok", false}, {"error", failure}};
            goodybox::sortOcrBoxesReadingOrder(boxes);
            QStringList lines;
            for (const auto &box : boxes)
                lines << box.text;
            return QJsonObject{{"ok", true},
                               {"text", lines.join(QLatin1Char('\n'))},
                               {"image_path", path}};
        }

        *isError = true;
        return QJsonObject{{"error", QStringLiteral("未知工具：%1").arg(name)}};
    };

    // 工具全集只构建一次（reader 线程启动前）：核心 + 域按模块过滤合并
    //（描述符是静态纯函数输出）
    QJsonArray tools = goodybox::mcpToolDescriptors(moduleId);
    const QJsonArray domainTools = goodybox::domainToolDescriptors(moduleId);
    for (const QJsonValue &t : domainTools)
        tools.append(t);

    // serverInfo 名（initialize 应答）：goodybox-<模块>，客户端可分辨连接对象
    const QString serverName = QStringLiteral("goodybox-") + moduleId;

    // 请求处理（主线程）：协议分支已抽纯到 mcpHandleFrame（McpTools，可单测）；
    // 本壳只负责注入「心跳 + 工具分发」回调与写回应答
    auto handleMessage = [&](const QString &line) {
        QByteArray out;
        if (goodybox::mcpHandleFrame(
                line, tools,
                [&](const QString &name, const QJsonObject &args, bool *isError) {
                    // 心跳：协议身份写入，绑定 agent 工具调用（先于分发，原口径）
                    goodybox::touchMcpHeartbeat(goodybox::Paths::dataRoot());
                    return dispatchTool(name, args, isError);
                },
                &out, serverName))
            writeLine(out);
    };

    // stdin 读取线程：行 → 主线程队列（跨线程 invokeMethod 到 app 线程）
    std::thread reader([&] {
        std::string line;
        while (!closed.load() && std::getline(std::cin, line)) {
            const QString qline = QString::fromUtf8(QByteArray::fromStdString(line));
            QMetaObject::invokeMethod(
                &app,
                [&handleMessage, qline] { handleMessage(qline); },
                Qt::QueuedConnection);
        }
        closed.store(true);
        QMetaObject::invokeMethod(
            &app,
            [] { QCoreApplication::quit(); },
                                  Qt::QueuedConnection);
    });

    const int rc = app.exec();
    closed.store(true);
    // 读线程阻塞在管道 getline 上：客户端关闭管道后 getline 返回、线程自然
    // 结束；此处 detach（强 join 会挂，进程退出由 OS 回收）
    if (reader.joinable())
        reader.detach();
    return rc;
}

} // namespace goodybox
