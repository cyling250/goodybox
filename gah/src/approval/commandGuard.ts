// ============================================================
// approval/commandGuard.ts：DSH sandbox-policy 启发式命令安全围栏。
//
// Windows 下 shell 工具默认在工作区 cwd 运行但无内核级容器隔离，
// 本模块在 spawn 子进程前做毫秒级静态安全审查，拦截不可逆的系统破坏、
// 根目录递归删除、高危注册表篡改与远程盲执行（curl|sh / irm|iex）。
// 拦截后返回清晰的中文原因文本，交由模型自纠或请用户手动确认执行。
// ============================================================

export type CommandGuardResult =
  | { allowed: true }
  | { allowed: false; ruleId: string; reason: string };

interface GuardRule {
  id: string;
  pattern: RegExp;
  reason: string;
}

const GUARD_RULES: GuardRule[] = [
  {
    id: "disk-destruction",
    pattern: /(?:^|[;&|]\s*)(?:format(?:\.com)?\s+[a-z]:|diskpart\b|bcdedit\b|cipher\s+\/w)/i,
    reason: "禁止执行磁盘格式化、分区或引导篡改命令",
  },
  {
    id: "system-power",
    pattern: /(?:^|[;&|]\s*)(?:shutdown(?:\.exe)?\s+.*[/-][srp]\b|stop-computer\b|restart-computer\b)/i,
    reason: "禁止自动关机或重启电脑，避免未保存工作丢失",
  },
  {
    id: "registry-hklm-delete",
    pattern: /\breg(?:\.exe)?\s+delete\s+["']?(?:hklm|hkey_local_machine|hkcr|hkey_classes_root|hku|hkey_users)\b/i,
    reason: "禁止删除系统级注册表键",
  },
  {
    id: "root-recursive-delete",
    pattern:
      /(?:\brm\s+-[a-z]*r[a-z]*f[a-z]*\s+(?:\/(?:\s|$|\*)|~\/?(?:\s|$))|\b(?:rd|rmdir)\s+.*\/s.*["']?(?:[a-z]:\\(?:\s|["']|$)|[a-z]:\\(?:windows|program files|users)(?:\\)?["']?(?:\s|$))|\bremove-item\b.*-recurse.*["']?(?:[a-z]:\\(?:\s|["']|$)|[a-z]:\\(?:windows|program files|users)(?:\\)?["']?(?:\s|$)))/i,
    reason: "禁止对系统根目录、Windows 或用户主目录执行递归删除",
  },
  {
    id: "remote-pipe-exec",
    pattern:
      /(?:\b(?:curl|wget)\b[^|]*\|\s*(?:sh|bash|zsh|pwsh|powershell)\b|\b(?:irm|iwr|invoke-restmethod|invoke-webrequest)\b[^|]*\|\s*(?:iex|invoke-expression)\b)/i,
    reason: "禁止直接管道执行未经审查的远程脚本（curl|sh / irm|iex）",
  },
];

export function checkShellCommandSafety(command: string): CommandGuardResult {
  const normalized = command.replace(/\r?\n/g, " ").trim();
  if (!normalized) return { allowed: true };
  for (const rule of GUARD_RULES) {
    if (rule.pattern.test(normalized)) {
      return {
        allowed: false,
        ruleId: rule.id,
        reason: `安全围栏已拦截（${rule.id}）：${rule.reason}。如确需执行，请由用户本人在终端手动确认操作。`,
      };
    }
  }
  return { allowed: true };
}
