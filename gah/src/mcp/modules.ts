// ============================================================
// 内置 MCP 模块目录（T-120 拆分）：与 C++ 侧 src/mcpserver/McpModules.cpp
// 镜像（两处同步改）。每个功能模块 = 一个独立 stdio server exe，网页按本
// 目录分组渲染模块卡片；TOOL_NAME_ALIASES 供 web-state 旧键名迁移。
// ============================================================

export interface McpModuleMeta {
  /** 模块 id（= exe 名后缀、config.mcp.builtin 键、C++ GOODYBOX_MCP_MODULE） */
  id: string;
  /** 中文模块名（网页卡片标题） */
  title: string;
  /** 模块功能描述（网页卡片副标题） */
  description: string;
  /** 可执行文件名（与 GoodyBox.exe 同目录） */
  exe: string;
}

export const MCP_MODULES: McpModuleMeta[] = [
  { id: "calendar", title: "日历", description: "桌面日历日程增删查与显示设置读写", exe: "goodybox_mcp_calendar.exe" },
  { id: "todo", title: "代办", description: "桌面日历代办清单的增删改查与完成标记", exe: "goodybox_mcp_todo.exe" },
  { id: "activity", title: "活动监控", description: "本机活动日志读取与监控参数设置（日报取数）", exe: "goodybox_mcp_activity.exe" },
  { id: "box", title: "收纳盒", description: "收纳盒目录查询与内容增删", exe: "goodybox_mcp_box.exe" },
  { id: "translate", title: "翻译", description: "领域术语注入的文本翻译（与划词翻译同一 API）", exe: "goodybox_mcp_translate.exe" },
  { id: "system", title: "系统设置", description: "系统信息查询与应用内设置读写", exe: "goodybox_mcp_system.exe" },
  { id: "capture", title: "截图识别", description: "整屏截图、离线 OCR 与截图历史检索", exe: "goodybox_mcp_capture.exe" },
  { id: "search", title: "全局搜索", description: "全盘秒搜（快照索引文件内容/文件名）", exe: "goodybox_mcp_search.exe" },
  { id: "digest", title: "摘要", description: "日报/月报的落盘、读取、目录与全文检索", exe: "goodybox_mcp_digest.exe" },
];

/** 工具名旧→新归一（T-120 改名兼容；与 C++ mcpNormalizeToolName 镜像） */
export const TOOL_NAME_ALIASES: Record<string, string> = {
  goodybox_write_daily_digest: "goodybox_digest_write_daily",
  goodybox_read_daily_digest: "goodybox_digest_read_daily",
  goodybox_write_monthly_digest: "goodybox_digest_write_monthly",
  goodybox_read_monthly_digest: "goodybox_digest_read_monthly",
  goodybox_ocr_image: "goodybox_capture_ocr_image",
};

/** web-state 旧键名迁移（幂等：新名原样返回） */
export function normalizeToolName(name: string): string {
  return TOOL_NAME_ALIASES[name] ?? name;
}
