#pragma once

#include <QVector>
#include <QString>

namespace goodybox {

// ============================================================
// McpModules：域工具模块目录（T-138 起）。九个 stdio server exe 已随
// 「内置接口转 CLI」退役——本单元只剩模块目录与旧名归一，供内部工具
// 设置页按模块分组、CLI/测试按模块过滤工具面。
//   ① 模块目录（id/中文名；与内部工具设置页分组同源）
//   ② 旧工具名 → 新名归一（拆分改名兼容：digest/capture 两组共 5 件）
// 原 runMcpServerModule stdio 泵随 exe 退役删除。
// ============================================================

// 模块规格（title 与内部工具设置页分组同源）
struct McpModuleSpec
{
    const char *id;    // 模块 id（= 域工具名中段：goodybox_<module>_...）
    const char *title; // 中文模块名
};

// 全部模块（顺序即设置页展示顺序）
const QVector<McpModuleSpec> &mcpModuleSpecs();

// 按 id 查模块（未命中返回 nullptr）
const McpModuleSpec *mcpModuleSpec(const QString &id);

// 注：T-120 的「工具名旧→新归一」表（mcpNormalizeToolName）已随 T-138 CLI 化删除。
// 内置九模块 stdio server 退役后，C++ 侧不再有「按 MCP 旧名查工具」的调用方；
// 现仅 gah 侧 gah/src/mcp/modules.ts 的同名表仍在用（职责是 web-state 旧键名
// 迁移与工具开关快照归一，与本仓工具分发无关）。CLI 侧工具名不做归一——
// 分发按名字精确查表，传旧名即「未知工具」，口径单一更利于排查。

} // namespace goodybox
