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

// 工具名旧→新归一（T-120 改名兼容：旧档会话/缓存提示词里的 5 个旧名仍可调）
//   goodybox_write_daily_digest   → goodybox_digest_write_daily
//   goodybox_read_daily_digest    → goodybox_digest_read_daily
//   goodybox_write_monthly_digest → goodybox_digest_write_monthly
//   goodybox_read_monthly_digest  → goodybox_digest_read_monthly
//   goodybox_ocr_image            → goodybox_capture_ocr_image
QString mcpNormalizeToolName(const QString &name);

} // namespace goodybox
