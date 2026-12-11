// ============================================================
// McpModules 实现：模块目录 + 旧名归一（T-138 起；stdio 泵已随九模块
// exe 退役删除，文件协议层 mcpHandleFrame 仍在 McpTools.cpp 供单测）
// ============================================================

#include "McpModules.h"

#include <QVector>

namespace goodybox {

namespace {

// 模块目录（title 与内部工具设置页分组同源改两处同步）
const QVector<McpModuleSpec> &moduleCatalog()
{
    static const QVector<McpModuleSpec> specs = {
        {"calendar", "日历"},
        {"todo",     "代办"},
        {"activity", "活动监控"},
        {"box",      "收纳盒"},
        {"translate", "翻译"},
        {"system",   "系统设置"},
        {"capture",  "截图识别"},
        {"search",   "全局搜索"},
        {"digest",   "摘要"},
    };
    return specs;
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

} // namespace goodybox
