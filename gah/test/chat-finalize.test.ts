// runChat 失败收口集成用例（数据完整性批2）：main.ts 不在可导入面
//（gateway.test.ts 同款口径），故起真实 main.ts 子进程——独立 GAH_HOME、
// 随机端口、provider 指向已关闭的本地端口（不出网），chat 轮必抛后断言
// runs 行 status=failed 且 error 非空（修复前该行永久停留 running）。
import { spawn } from "node:child_process";
import { mkdtemp, writeFile } from "node:fs/promises";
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

describe("runChat 失败收口（chat 轮必抛 → runs 行落 failed）", () => {
  it("provider 指向关闭端口：SSE 回 error，runs 行 status=failed 且 error 非空", async () => {
    const home = await mkdtemp(path.join(tmpdir(), "gah-chatfail-"));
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
    const child = spawn(process.execPath, [path.join(ROOT, "src", "main.ts")], {
      cwd: ROOT,
      env: { ...process.env, GAH_HOME: home },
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

      // chat 轮必抛（关闭端口 → 网络错误重试耗尽）→ 网关 SSE 回 error 事件
      const resp = await fetch(`${base}/chat?token=${token}`, {
        method: "POST",
        headers: { "content-type": "application/json" },
        body: JSON.stringify({ text: "必失败的一轮" }),
      });
      expect(resp.ok).toBe(true);
      const sse = await resp.text(); // 读到流结束 = 网关已回完 error 并收流
      expect(sse).toContain('"type":"error"');

      // 收口断言：runs 行落 failed 且 error 非空（修复前停留 running 且无行）
      const { runs } = (await (
        await fetch(`${base}/query?source=chat&status=failed&token=${token}`)
      ).json()) as { runs: Array<{ id: string; status: string; error: string | null }> };
      expect(runs).toHaveLength(1);
      expect(runs[0].status).toBe("failed");
      expect((runs[0].error ?? "").length).toBeGreaterThan(0);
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
    }
  }, 40_000);
});
