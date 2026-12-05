// wake 主链真子进程集成用例（R5-T02，运行 #5 批 D）：main.ts 不在可导入面
//（gateway.test.ts 同款口径），仿 chat-finalize.test.ts 先例起真实 main.ts
// 子进程——独立 GAH_HOME、随机端口、provider 指向已关闭的本地端口（不出网）。
// 一条用例跑两条 wake 链失败收口：①POST /wake（source=schedule，带 dedupKey
// 贯穿投递链）→ runs 行落 failed 且 error 非空 ＋ outbox/失败-记录归纳-<id8>.md
// 落盘（writeOutboxFailure 消费面：三件套失败知情权，成功静默）；②POST
// /task/create 建单即按 task:<id> 唤醒 → 任务状态迁移 accepted→failed。
// 耗时说明：provider 重试耗尽（退避 1s+5s，3 次尝试）每条 run ≈6-8s，两条
// 串行 + 起服 ≈16s——per-test 预算放宽到 75s（vitest 文件级默认 15s 不够）。
import { spawn } from "node:child_process";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { createServer } from "node:net";
import { tmpdir } from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { describe, expect, it } from "vitest";

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");

/** 找一个刚释放的本地端口（绑定后立即关闭，连接必 ECONNREFUSED） */
function closedPort(): Promise<number> {
  return new Promise((resolve, reject) => {
    const srv = createServer();
    srv.listen(0, "127.0.0.1", () => {
      const port = (srv.address() as { port: number }).port;
      srv.close(() => resolve(port));
    });
    srv.on("error", reject);
  });
}

interface FailedRow {
  id: string;
  source: string;
  status: string;
  error: string | null;
}

describe("wake 主链（真 sidecar：wake → run 失败 → 落账/失败落盘/任务迁移）", () => {
  it("provider 指向关闭端口：schedule 失败件 outbox 落盘、task 状态迁移 failed、runs 行落账", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-wakefail-"));
    const port = await closedPort();
    await writeFile(
      path.join(home, "config.json"),
      JSON.stringify({
        provider: {
          baseURL: `http://127.0.0.1:${port}/v1`,
          apiKey: "test-key",
          model: "test-model",
          contextTokens: 4096,
        },
      }),
      "utf8",
    );
    // 剥离 MCP 目录注入（main-webstate.test.ts 同款）：子进程不拉起任何
    // MCP server（测试进程零残留红线）
    const env = { ...process.env };
    for (const k of ["GAH_HOME", "GAH_MCP_DIR", "GAH_MCP_SERVER", "GAH_OVERRIDES_FILE"]) delete env[k];
    env.GAH_HOME = home;
    const child = spawn(process.execPath, [path.join(ROOT, "src", "main.ts")], {
      cwd: ROOT,
      env,
      stdio: ["ignore", "pipe", "pipe"],
    });
    let bootLog = "";
    child.stdout?.on("data", (c) => {
      bootLog += String(c);
    });
    child.stderr?.on("data", (c) => {
      bootLog += String(c);
    });
    try {
      const gatewayUrl = await new Promise<string>((resolve, reject) => {
        const timer = setTimeout(
          () => reject(new Error(`网关未按时起服：\n${bootLog}`)),
          15_000,
        );
        child.once("exit", (code) => {
          clearTimeout(timer);
          reject(new Error(`子进程提前退出 code=${code}：\n${bootLog}`));
        });
        const kick = (): void => {
          const m = /gah gateway: (\S+)/.exec(bootLog);
          if (!m) return;
          clearTimeout(timer);
          child.removeAllListeners("exit");
          resolve(m[1]);
        };
        child.stdout?.on("data", kick);
        child.stderr?.on("data", kick);
      });
      const u = new URL(gatewayUrl);
      const token = u.searchParams.get("token") ?? "";
      const base = `${u.protocol}//${u.host}`;

      // ① schedule 源 wake（带 dedupKey）：文本含「定时归纳」标记 →
      // scheduleKind 判「记录归纳」→ 失败落盘文件名可预知
      const wake = await fetch(`${base}/wake?token=${token}`, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({
          source: "schedule",
          text: "定时归纳：记一笔（必失败链路）",
          dedupKey: "evt-batchd-1",
        }),
      });
      expect(wake.ok).toBe(true);
      const { id: scheduleRunId } = (await wake.json()) as { id: string };

      // ② task 源：/task/create 建单即按 task:<id> 唤醒
      const created = await fetch(`${base}/task/create?token=${token}`, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ title: "必失败的任务", detail: "provider 不可达" }),
      });
      expect(created.ok).toBe(true);
      const { task } = (await created.json()) as { task: { id: string } };

      // 等 run 终态：/query 轮询至两条 runs 行都落 failed（超时 45s）
      const deadline = Date.now() + 45_000;
      let failed: FailedRow[] = [];
      while (Date.now() < deadline) {
        const rows = (await (
          await fetch(`${base}/query?status=failed&token=${token}`)
        ).json()) as { runs: FailedRow[] };
        failed = rows.runs;
        if (failed.length >= 2) break;
        await new Promise((r) => setTimeout(r, 500));
      }
      expect(failed.length, `45s 内应见到 2 条 failed 行，实际 ${failed.length}`).toBeGreaterThanOrEqual(2);
      const scheduleRow = failed.find((r) => r.id === scheduleRunId);
      expect(scheduleRow, "schedule wake 应落 failed 行").toBeTruthy();
      expect(scheduleRow!.source).toBe("schedule");
      expect((scheduleRow!.error ?? "").length).toBeGreaterThan(0);
      const taskRow = failed.find((r) => r.source === `task:${task.id}`);
      expect(taskRow, "task wake 应落 failed 行（source=task:<id>）").toBeTruthy();

      // writeOutboxFailure 消费面：schedule 失败件一事一文件（成功静默，
      // 失败必须让人知道）——失败-记录归纳-<id8>.md，围栏内含失败原因
      const failureBody = await readFile(
        path.join(home, "outbox", `失败-记录归纳-${scheduleRunId.slice(0, 8)}.md`),
        "utf8",
      );
      expect(failureBody).toContain(`run ${scheduleRunId.slice(0, 8)}`);
      expect(failureBody).toContain("```"); // markdown 代码围栏完整
      expect((failureBody.match(/```/g) ?? []).length).toBeGreaterThanOrEqual(2);
      expect(failureBody.length).toBeGreaterThan(30); // 围栏内有真实错误文本

      // tasks 状态迁移：accepted → running → failed（终态失败在任务页可见）
      const list = (await (
        await fetch(`${base}/tasks?token=${token}`)
      ).json()) as { tasks: Array<{ id: string; status: string }> };
      expect(list.tasks.find((t) => t.id === task.id)?.status).toBe("failed");
    } finally {
      child.kill();
      await new Promise<void>((resolve) => {
        if (child.exitCode !== null) return resolve();
        const t = setTimeout(() => {
          child.kill("SIGKILL");
          resolve();
        }, 3_000);
        child.once("exit", () => {
          clearTimeout(t);
          resolve();
        });
      });
      // 临时目录收尾（验收卫生项）：断言已全部完成，残留 home 全套清理
      await rm(home, { recursive: true, force: true });
    }
  }, 75_000);
});
