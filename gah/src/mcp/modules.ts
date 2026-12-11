// ============================================================
// MCP 工具名归一（原 T-120 内置模块目录文件；goodybox-cli 切换删除内置
// 九模块后仅存别名表）：TOOL_NAME_ALIASES 供 web-state 旧键名迁移（T-120
// 改名兼容）。模块 id 清单与目录镜像随内置九模块 server 删除而移除。
// ============================================================

/** 工具名旧→新归一（T-120 改名兼容） */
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
