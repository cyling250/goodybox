// admin/contextAdmin 用例（工单批2）：
//   1. 落账 fire-and-forget 磁盘异常不外逸——session append 类方法 reject
//      时 handler 照常同步返回、错误被 console.error 留痕（无 catch 的
//      reject 会成 unhandled rejection 崩侧车）；
//   2. AGENTS.md 32KB 截断按 UTF-8 字节口径（对齐保存侧
//      Buffer.byteLength）：纯 CJK 大档不再整档放行，切片不产 U+FFFD。
import { mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { afterEach, describe, expect, it, vi } from "vitest";
import { createContextAdmin, type ContextAdminDeps } from "../src/admin/contextAdmin.ts";
import type { JsonlSession } from "../src/session/store.ts";

/** 假 session：append 类方法可配 reject（批2 磁盘异常注入点） */
function fakeSession(rejectAppend: boolean): JsonlSession {
  const fail = async (): Promise<void> => {
    throw new Error("disk-boom（模拟磁盘异常）");
  };
  return {
    messages: () => [{ role: "user", content: "旧消息" }],
    appendCompacted: rejectAppend ? fail : async () => undefined,
    appendMessage: rejectAppend ? fail : async () => undefined,
  } as unknown as JsonlSession;
}

function createAdmin(session: JsonlSession, home: string) {
  const deps: ContextAdminDeps = {
    home,
    session,
    skillsRoot: path.join(home, "skills"),
    initialSkills: [],
    windowTokens: () => 65536,
    runtimeStats: () => ({ last: null, compactions: 0 }),
    webState: { read: () => ({ disabledSkills: [], disabledTools: [] }), write: () => true },
  };
  return createContextAdmin(deps);
}

describe("contextAdmin 落账异常不外逸（批2）", () => {
  afterEach(() => {
    vi.restoreAllMocks();
  });

  it("contextDelete：appendCompacted reject → 照常回 deleted:true、错误被留痕、无 unhandled rejection", async () => {
    const errSpy = vi.spyOn(console, "error").mockImplementation(() => {});
    const home = await mkdtemp(path.join(tmpdir(), "gah-ca-"));
    const admin = createAdmin(fakeSession(true), home);
    // handler 同步返回不受落账失败影响（响应行为零改动）
    expect(admin.contextDelete("message", "0")).toEqual({ deleted: true });
    await new Promise((r) => setTimeout(r, 0)); // 让 reject 的 catch 微任务跑完
    expect(errSpy).toHaveBeenCalled();
    const logged = String(errSpy.mock.calls.at(-1)?.[0]);
    expect(logged).toContain("删除消息落账失败");
    expect(logged).toContain("disk-boom"); // 原始错误留痕
  });

  it("contextInject：appendMessage reject → 照常回 injected:true、错误被留痕", async () => {
    const errSpy = vi.spyOn(console, "error").mockImplementation(() => {});
    const home = await mkdtemp(path.join(tmpdir(), "gah-ca2-"));
    const admin = createAdmin(fakeSession(true), home);
    expect(admin.contextInject("  注入一条上下文  ")).toEqual({ injected: true });
    await new Promise((r) => setTimeout(r, 0));
    expect(errSpy).toHaveBeenCalled();
    expect(String(errSpy.mock.calls.at(-1)?.[0])).toContain("注入消息落账失败");
  });
});

describe("contextAdmin AGENTS.md 字节口径截断（批2）", () => {
  const CAP = 32 * 1024;

  it("纯 CJK 大档（码元数不超、字节数超）promptGet 按字节截断：≤32KB、无 U+FFFD、带标记", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-ca3-"));
    // 16_000 个汉字 = 16_000 码元（旧读侧口径不截、整档 48KB 字节进提示词）
    // 但 48_000 字节 > 32KB（新口径截断，对齐保存侧）
    const cjk = "测".repeat(16_000);
    expect(cjk.length).toBeLessThanOrEqual(CAP);
    expect(Buffer.byteLength(cjk, "utf8")).toBeGreaterThan(CAP);
    await writeFile(path.join(home, "AGENTS.md"), cjk, "utf8");
    const got = createAdmin(fakeSession(false), home).promptGet() as { content: string };
    expect(got.content).toContain("…[已截断]");
    const body = got.content.replace("\n…[已截断]", "");
    expect(Buffer.byteLength(body, "utf8")).toBeLessThanOrEqual(CAP);
    expect(got.content.includes("\uFFFD")).toBe(false); // 切片落在字符边界
  });

  it("未超限小档原样返回（不带截断标记）——既有行为不变", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-ca4-"));
    await writeFile(path.join(home, "AGENTS.md"), "# 禁令\n工作区外零触碰", "utf8");
    const got = createAdmin(fakeSession(false), home).promptGet() as { content: string };
    expect(got.content).toBe("# 禁令\n工作区外零触碰");
  });
});
