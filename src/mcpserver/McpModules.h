#pragma once

#include <QVector>
#include <QString>

namespace goodybox {

// ============================================================
// McpModules：MCP 域拆分（T-120）——9 个功能模块各成一个独立 MCP stdio
// server exe，工具面按模块隔离（GAH 侧 McpHub 按模块拉起/停收，网页按
// 模块卡片分组展示，对齐 ZCode「插件=功能模块=一个 MCP server」口径）。
// 协议帧处理与工具实现不变（McpTools 单表注册表），本单元只做：
//   ① 模块目录（id/中文名/exe 名，gah/src/mcp/modules.ts 为其 TS 镜像）
//   ② 旧工具名 → 新名归一（拆分改名兼容：digest/capture 两组共 5 件）
//   ③ runMcpServerModule：模块 server 的公共 stdio 泵（原 main.cpp，
//     module_main.cpp 经 GOODYBOX_MCP_MODULE 编译期注入模块 id）
// ============================================================

// 模块规格（title 与 gah 侧 modules.ts 同源改两处同步）
struct McpModuleSpec
{
    const char *id;      // 模块 id（= exe 名后缀、GAH config.mcp.builtin 键）
    const char *title;   // 中文模块名（网页卡片标题口径）
    const char *exeName; // 可执行文件名（与 GoodyBox.exe 同目录部署）
};

// 全部模块（顺序即网页展示顺序）
const QVector<McpModuleSpec> &mcpModuleSpecs();

// 按 id 查模块（未命中返回 nullptr）
const McpModuleSpec *mcpModuleSpec(const QString &id);

// 工具名旧→新归一（T-120 改名兼容：旧档会话/缓存提示词里的 5 个旧名仍可调）
//   goodybox_write_daily_digest   → goodybox_digest_write_daily
//   goodybox_read_daily_digest    → goodybox_digest_read_daily
//   goodybox_write_monthly_digest → goodybox_digest_write_monthly
//   goodybox_read_monthly_digest  → goodybox_digest_read_monthly
//   goodybox_ocr_image            → goodybox_capture_ocr_image
QString mcpNormalizeToolName(const QString &name);

// 模块 server 主入口（module_main.cpp 唯一调用点）：模块 id 由薄入口以
// 运行时参数传入——GOODYBOX_MCP_MODULE 宏只注入 exe 目标的 module_main.cpp，
// 静态库内的泵实现拿不到（T-120 实测：库侧字符串化会落到标识符本身）。
// 构建该模块工具子集 → QGuiApplication + stdio 泵；返回 app.exec() 退出码；
// stdin EOF（客户端关管道）即退出
int runMcpServerModule(const char *moduleId, int argc, char *argv[]);

} // namespace goodybox
