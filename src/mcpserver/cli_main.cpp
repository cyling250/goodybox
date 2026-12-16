// ============================================================
// goodybox-cli 薄入口（T-138）：内置域接口的命令行面——AI 经 shell 工具
// 直调，取代 MCP 九模块 stdio 直连（T-120 裁决被 T-138 路线裁决取代）。
// 工具逻辑零重写：子命令 = 域工具名（可带/不带 goodybox_ 前缀），参数
// JSON 透传 runDomainTool 单表注册表；tools 子命令列出全部工具 schema。
//
// 用法：
//   goodybox-cli <tool> [--json '<args-json>'] [--data-root <dir>]
//   goodybox-cli tools [--module <id>]
//   退出码：0 = 工具受理成功（payload 可能仍带业务错误字段）；1 = 用法
//   错误/工具失败（isError）。
// ============================================================

#include "McpTools.h"
#include "core/paths/Paths.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>

using namespace goodybox;

namespace {

void printUsage()
{
    std::fputs(
        "用法：goodybox-cli <tool> [--json '<args-json>'] [--data-root <dir>]\n"
        "      goodybox-cli tools [--module <id>]\n"
        "  <tool>  域工具名（goodybox_cli 工具清单见 `goodybox-cli tools`），\n"
        "          可带/不带 goodybox_ 前缀（todo_edit 与 goodybox_todo_edit 等价）\n"
        "  --json  工具参数（JSON 对象字面量；缺省 {}）\n"
        "  输出：payload JSON（stdout）；isError 时退出码 1\n",
        stdout);
}

} // namespace

int main(int argc, char *argv[])
{
    // QCoreApplication：Paths::dataRoot() 走 QStandardPaths 需要实例在
    QCoreApplication app(argc, argv);
    // 数据根同源（T-150，P-121 家族）：CLI 进程缺 org/app 名时 QStandardPaths
    // 漂到 goodybox-cli/ 独立目录——digest_list/search 恒空、活动/日报读写落
    // 错盘（T-147 只修了 dirty 通道，数据根未修）。与桌面 main.cpp 同名同源，
    // Paths::dataRoot() 单一出口即恢复 %LOCALAPPDATA%/GoodyBox/GoodyBox
    QCoreApplication::setOrganizationName(QStringLiteral("GoodyBox"));
    QCoreApplication::setApplicationName(QStringLiteral("GoodyBox"));

    QStringList raw;
    for (int i = 1; i < argc; ++i)
        raw << QString::fromLocal8Bit(argv[i]);

    if (raw.isEmpty() || raw.first() == QStringLiteral("-h")
        || raw.first() == QStringLiteral("--help")) {
        printUsage();
        return raw.isEmpty() ? 1 : 0;
    }

    // --data-root 注入（测试/排查用）；缺省走 Paths 单一出口
    QString dataRootOverride;
    int i = 0;
    QString tool;
    while (i < raw.size()) {
        const QString a = raw.at(i);
        if (a == QStringLiteral("--data-root") && i + 1 < raw.size()) {
            dataRootOverride = raw.at(++i);
        } else if (a == QStringLiteral("--json") && i + 1 < raw.size()) {
            // 参数 JSON 在下方工具分发前解析（占位先跳过）
        } else if (tool.isEmpty()) {
            tool = a;
        }
        ++i;
    }

    const QString dataRoot =
        dataRootOverride.isEmpty() ? Paths::dataRoot() : dataRootOverride;
    // flag 全量生效（T-150）：activity/digest 存储定位走 Paths 单一出口
    //（touchDirty 同口径），须注入 override 才能被 --data-root 重定向——
    // 仅测试/排查用；缺省走上面 dataRoot 同一出口
    if (!dataRootOverride.isEmpty())
        Paths::setDataRootOverride(dataRootOverride);

    if (tool == QStringLiteral("tools")) {
        // 工具清单：全部域工具的 name/description/module/schema（模块过滤可
        // 选）；逐项附 enabled=GAH 家 ui-cli-tools.json 停用集状态（与调用
        // 门禁同源；停用工具调用会被拒）
        QString moduleFilter;
        for (int j = 1; j < raw.size(); ++j) {
            if (raw.at(j) == QStringLiteral("--module") && j + 1 < raw.size())
                moduleFilter = raw.at(++j);
        }
        QJsonArray descriptors =
            moduleFilter.isEmpty()
                ? domainToolDescriptors()
                : domainToolDescriptors(moduleFilter);
        // 停用集（短名；与调用门禁同一文件同一解析）
        QStringList disabled;
        {
            const QString home = qEnvironmentVariable("GAH_HOME").isEmpty()
                                     ? Paths::gahHome()
                                     : qEnvironmentVariable("GAH_HOME");
            QFile f(home + QStringLiteral("/ui-cli-tools.json"));
            if (f.open(QIODevice::ReadOnly)) {
                for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll())
                                               .object()
                                               .value(QStringLiteral("disabled"))
                                               .toArray())
                    disabled << v.toString();
            }
        }
        for (auto it = descriptors.begin(); it != descriptors.end(); ++it) {
            QJsonObject d = it->toObject();
            const QString shortName =
                d.value(QStringLiteral("name")).toString()
                    .remove(0, QStringLiteral("goodybox_").size());
            d.insert(QStringLiteral("enabled"), !disabled.contains(shortName));
            *it = d;
        }
        std::printf("%s\n",
                    QJsonDocument(descriptors).toJson(QJsonDocument::Indented).constData());
        return 0;
    }

    // 工具名归一：去 goodybox_ 前缀后两种形态都接受
    if (tool.startsWith(QStringLiteral("goodybox_")))
        tool.remove(0, QStringLiteral("goodybox_").size());
    const QString fullName = QStringLiteral("goodybox_") + tool;

    // --json 参数（允许出现在工具名前后）
    QJsonObject args;
    for (int j = 1; j < raw.size(); ++j) {
        if (raw.at(j) != QStringLiteral("--json") || j + 1 >= raw.size())
            continue;
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(
            raw.at(j + 1).toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            std::fprintf(stderr, "参数 --json 不是合法 JSON 对象：%s\n",
                         parseError.errorString().toUtf8().constData());
            return 1;
        }
        args = doc.object();
        ++j;
    }

    McpToolResult result;
    // 门禁（T-139b：GAH 网页「内部工具」逐工具开关）：停用集存 GAH 家
    // ui-cli-tools.json（{"disabled":["todo_delete",…]}，短名）——gateway
    // /cli/toggle 读写，CLI 每次现读即生效。GAH_HOME 由侧车环境透传；
    // 手工运行缺该变量时回落 Paths::gahHome()（与桌面写侧同源）
    {
        const QString home = qEnvironmentVariable("GAH_HOME").isEmpty()
                                 ? Paths::gahHome()
                                 : qEnvironmentVariable("GAH_HOME");
        QFile f(home + QStringLiteral("/ui-cli-tools.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonArray disabled = QJsonDocument::fromJson(f.readAll())
                                            .object()
                                            .value(QStringLiteral("disabled"))
                                            .toArray();
            for (const QJsonValue &v : disabled) {
                if (v.toString() == tool) {
                    std::fprintf(stderr, "工具 %s 已在设置「内部工具」中停用\n",
                                 fullName.toUtf8().constData());
                    return 1;
                }
            }
        }
    }
    // monitorBaseDir 与 MCP 泵同源（Paths::monitorDir 单一出口）
    const bool handled =
        runDomainTool(Paths::monitorDir(), dataRoot, fullName, args, &result);
    if (!handled) {
        std::fprintf(stderr, "未知工具：%s（清单见 `goodybox-cli tools`）\n",
                     tool.toUtf8().constData());
        return 1;
    }
    std::printf("%s\n",
                QJsonDocument(result.payload).toJson(QJsonDocument::Indented).constData());
    return result.isError ? 1 : 0;
}
