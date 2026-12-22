// ============================================================
// hooks/hooks.ts：借鉴 Pi Extensions / Claude Hooks 的极简生命周期钩子。
//
// 不引入重型插件框架，仅扫描 <gahHome>/hooks/ 目录：
// 1. 声明式 JSON 规则（*.json）：小白友好，零代码拦截/放行特定工具与参数；
// 2. 可选脚本钩子（*.mjs）：支持导出 beforeTool(ctx) / afterRun(ctx)；
// 3. 全部带 3s 超时与异常隔离，任何坏钩子绝不拖垮 GAH 侧车。
// ============================================================

import { existsSync, mkdirSync, readdirSync, readFileSync, unlinkSync, writeFileSync } from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";

export interface BeforeToolContext {
  toolName: string;
  argsText: string;
  runId: string;
}

export interface AfterRunContext {
  runId: string;
  source: string;
  userText: string;
  reply: string;
  turns: number;
  error?: string;
}

export type BeforeToolDecision =
  | { block: false }
  | { block: true; reason: string; hookName: string };

interface JsonHookRule {
  name?: string;
  enabled?: boolean;
  blockTools?: string[];
  matchArgs?: string;
  reason?: string;
}

interface LoadedHook {
  name: string;
  file: string;
  kind: "json" | "script";
  enabled: boolean;
  summary: string;
  beforeTool?: (ctx: BeforeToolContext) => Promise<BeforeToolDecision> | BeforeToolDecision;
  afterRun?: (ctx: AfterRunContext) => Promise<void> | void;
}

const HOOK_TIMEOUT_MS = 3000;

const HOOKS_README = `# GAH 轻量生命周期 Hooks（零插件框架）

将规则文件放入本目录即可生效（支持热重载）：

## 方式 1：零代码 JSON 规则（推荐）
新建任意 \`*.json\` 文件，例如 \`block-dangerous.json\`：
\`\`\`json
{
  "name": "禁止自动发布",
  "enabled": true,
  "blockTools": ["shell"],
  "matchArgs": "deploy --prod",
  "reason": "生产发布必须由人工手动确认"
}
\`\`\`

## 方式 2：ES Module 脚本（*.mjs）
导出 \`beforeTool(ctx)\` 或 \`afterRun(ctx)\` 函数（单次执行限时 3 秒，报错自动隔离不影响主进程）。
`;

async function withTimeout<T>(p: Promise<T>, ms: number, fallback: T): Promise<T> {
  let timer: ReturnType<typeof setTimeout> | undefined;
  try {
    return await Promise.race([
      p,
      new Promise<T>((resolve) => {
        timer = setTimeout(() => resolve(fallback), ms);
      }),
    ]);
  } catch {
    return fallback;
  } finally {
    if (timer) clearTimeout(timer);
  }
}

export function ensureHooksDir(home: string): string {
  const dir = path.join(home, "hooks");
  mkdirSync(dir, { recursive: true });
  const readme = path.join(dir, "README.md");
  if (!existsSync(readme)) {
    writeFileSync(readme, HOOKS_README, "utf8");
  }
  return dir;
}

export interface HookPresetDef {
  id: string;
  file: string;
  name: string;
  desc: string;
  rule: JsonHookRule;
}

export const BUILTIN_HOOK_PRESETS: HookPresetDef[] = [
  {
    id: "protect-sensitive-paths",
    file: "preset-protect-sensitive-paths.json",
    name: "保护系统与凭据目录",
    desc: "禁止 AI 读写 .ssh、System32、凭据或私钥文件，防止隐私泄露",
    rule: {
      name: "保护系统与凭据目录",
      enabled: true,
      blockTools: ["fs", "shell"],
      matchArgs: "\\.ssh|id_rsa|id_ed25519|system32|\\.goodybox-credentials|\\.env\\b",
      reason: "该操作命中了用户开启的「保护系统与凭据目录」规则，请先向用户说明",
    },
  },
  {
    id: "block-mass-delete",
    file: "preset-block-mass-delete.json",
    name: "拦截批量删除命令",
    desc: "禁止 AI 执行带 /s 或 -Recurse 的批量删目录/文件命令",
    rule: {
      name: "拦截批量删除命令",
      enabled: true,
      blockTools: ["shell"],
      matchArgs: "\\b(del|erase|rd|rmdir)\\s+.*\\/s\\b|\\bremove-item\\b.*-recurse|\\brm\\s+-[a-z]*r",
      reason: "批量删除风险较高，已由「拦截批量删除命令」规则阻止，请改用逐文件确认或交由用户手动删除",
    },
  },
  {
    id: "block-git-push-prod",
    file: "preset-block-git-push-prod.json",
    name: "禁止自动远程推送与发布",
    desc: "拦截 git push --force、npm publish 与生产发布命令，避免误操作上线",
    rule: {
      name: "禁止自动远程推送与发布",
      enabled: true,
      blockTools: ["shell"],
      matchArgs: "\\bgit\\s+push\\b|\\bnpm\\s+publish\\b|deploy\\s+--prod",
      reason: "对外推送或生产发布需由用户本人执行，已由「禁止自动远程推送与发布」规则拦截",
    },
  },
];

export class HookRegistry {
  private readonly dir: string;
  private hooks: LoadedHook[] = [];

  constructor(home: string) {
    this.dir = ensureHooksDir(home);
  }

  async reload(): Promise<void> {
    const next: LoadedHook[] = [];
    let files: string[] = [];
    try {
      files = readdirSync(this.dir).sort();
    } catch {
      this.hooks = [];
      return;
    }

    for (const file of files) {
      const full = path.join(this.dir, file);
      if (file.endsWith(".json")) {
        try {
          const rule = JSON.parse(readFileSync(full, "utf8")) as JsonHookRule;
          const name = rule.name?.trim() || file;
          const enabled = rule.enabled !== false;
          const tools = Array.isArray(rule.blockTools) ? rule.blockTools.map(String) : [];
          const regex = rule.matchArgs ? new RegExp(rule.matchArgs, "i") : null;
          next.push({
            name,
            file,
            kind: "json",
            enabled,
            summary: tools.length
              ? `拦截工具 [${tools.join(", ")}]${rule.matchArgs ? ` 匹配 /${rule.matchArgs}/` : ""}`
              : "自定义 JSON 规则",
            beforeTool: (ctx) => {
              if (!enabled) return { block: false };
              if (tools.length > 0 && !tools.includes(ctx.toolName) && !tools.includes("*")) {
                return { block: false };
              }
              if (regex && !regex.test(ctx.argsText)) return { block: false };
              if (tools.length === 0 && !regex) return { block: false };
              return {
                block: true,
                hookName: name,
                reason: rule.reason || `已被用户规则「${name}」拦截`,
              };
            },
          });
        } catch (err) {
          console.error(`gah hooks: 解析 ${file} 失败：${String(err)}`);
        }
      } else if (file.endsWith(".mjs")) {
        try {
          const mod = (await import(`${pathToFileURL(full).href}?t=${Date.now()}`)) as {
            name?: string;
            enabled?: boolean;
            beforeTool?: (ctx: BeforeToolContext) => unknown;
            afterRun?: (ctx: AfterRunContext) => unknown;
          };
          const name = typeof mod.name === "string" && mod.name.trim() ? mod.name.trim() : file;
          const enabled = mod.enabled !== false;
          next.push({
            name,
            file,
            kind: "script",
            enabled,
            summary: [
              typeof mod.beforeTool === "function" ? "beforeTool" : "",
              typeof mod.afterRun === "function" ? "afterRun" : "",
            ]
              .filter(Boolean)
              .join(" + ") || "空脚本",
            beforeTool:
              typeof mod.beforeTool === "function"
                ? async (ctx) => {
                    if (!enabled) return { block: false };
                    const res = (await mod.beforeTool!(ctx)) as { block?: boolean; reason?: string } | undefined;
                    if (res && res.block) {
                      return {
                        block: true,
                        hookName: name,
                        reason: res.reason || `已被脚本钩子「${name}」拦截`,
                      };
                    }
                    return { block: false };
                  }
                : undefined,
            afterRun:
              typeof mod.afterRun === "function"
                ? async (ctx) => {
                    if (!enabled) return;
                    await mod.afterRun!(ctx);
                  }
                : undefined,
          });
        } catch (err) {
          console.error(`gah hooks: 加载脚本 ${file} 失败：${String(err)}`);
        }
      }
    }
    this.hooks = next;
  }

  list(): Array<{ name: string; file: string; kind: "json" | "script"; enabled: boolean; summary: string }> {
    return this.hooks.map(({ name, file, kind, enabled, summary }) => ({
      name,
      file,
      kind,
      enabled,
      summary,
    }));
  }

  listPresets(): Array<{ id: string; name: string; desc: string; enabled: boolean }> {
    return BUILTIN_HOOK_PRESETS.map((p) => {
      const full = path.join(this.dir, p.file);
      let enabled = false;
      if (existsSync(full)) {
        try {
          const parsed = JSON.parse(readFileSync(full, "utf8")) as JsonHookRule;
          enabled = parsed.enabled !== false;
        } catch {
          enabled = false;
        }
      }
      return { id: p.id, name: p.name, desc: p.desc, enabled };
    });
  }

  async togglePreset(presetId: string, enabled: boolean): Promise<{ ok: boolean; error?: string }> {
    const preset = BUILTIN_HOOK_PRESETS.find((p) => p.id === presetId);
    if (!preset) return { ok: false, error: "未知安全规则预设" };
    const full = path.join(this.dir, preset.file);
    if (enabled) {
      writeFileSync(full, JSON.stringify({ ...preset.rule, enabled: true }, null, 2) + "\n", "utf8");
    } else if (existsSync(full)) {
      try {
        unlinkSync(full);
      } catch {
        writeFileSync(full, JSON.stringify({ ...preset.rule, enabled: false }, null, 2) + "\n", "utf8");
      }
    }
    await this.reload();
    return { ok: true };
  }

  async runBeforeTool(ctx: BeforeToolContext): Promise<BeforeToolDecision> {
    for (const h of this.hooks) {
      if (!h.enabled || !h.beforeTool) continue;
      const decision = await withTimeout(
        Promise.resolve().then(() => h.beforeTool!(ctx)),
        HOOK_TIMEOUT_MS,
        { block: false } as BeforeToolDecision,
      );
      if (decision.block) return decision;
    }
    return { block: false };
  }

  async runAfterRun(ctx: AfterRunContext): Promise<void> {
    for (const h of this.hooks) {
      if (!h.enabled || !h.afterRun) continue;
      await withTimeout(
        Promise.resolve().then(() => h.afterRun!(ctx)),
        HOOK_TIMEOUT_MS,
        undefined,
      );
    }
  }
}
