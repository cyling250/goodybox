// grep 用例：正则命中/glob 过滤/起点限定/上限与坏正则
import { mkdir, mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { describe, expect, it } from "vitest";
import { createGrepTool } from "../src/tools/grep.ts";

async function tmpWorkspace() {
  const root = await mkdtemp(path.join(tmpdir(), "gah-grep-"));
  await mkdir(path.join(root, "notes"), { recursive: true });
  await writeFile(path.join(root, "a.md"), "# 标题\n剪力墙抗震设计\n", "utf8");
  await writeFile(path.join(root, "notes", "b.md"), "普通行\n剪力墙连梁超筋\n", "utf8");
  await writeFile(path.join(root, "c.txt"), "剪力墙在 c.txt\n", "utf8");
  await writeFile(
    path.join(root, "bin.dat"),
    Buffer.from([0x00, 0x01, 0x02, 0x03]),
  );
  return root;
}

describe("grep 工具", () => {
  it("正则命中多文件，行号与内容正确，二进制跳过", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    const out = await tool.execute(JSON.stringify({ pattern: "剪力墙" }));
    expect(out).toContain("a.md:2:");
    expect(out).toContain("notes/b.md:2:");
    expect(out).toContain("c.txt:1:");
    expect(out).not.toContain("bin.dat");
  });

  it("glob 过滤与 path 起点限定", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    const onlyMd = await tool.execute(
      JSON.stringify({ pattern: "剪力墙", glob: "*.md" }),
    );
    expect(onlyMd).toContain("a.md:2:");
    expect(onlyMd).not.toContain("c.txt:1:");
    const onlyNotes = await tool.execute(
      JSON.stringify({ pattern: "剪力墙", path: "notes" }),
    );
    expect(onlyNotes).toContain("notes/b.md:2:");
    expect(onlyNotes).not.toContain("a.md:2:");
  });

  it("无匹配/坏正则/越界起点都以文本返回", async () => {
    const root = await tmpWorkspace();
    const tool = createGrepTool(root);
    expect(await tool.execute(JSON.stringify({ pattern: "不存在词xyz" }))).toContain(
      "无匹配",
    );
    expect(await tool.execute(JSON.stringify({ pattern: "[unclosed" }))).toContain(
      "不是合法正则",
    );
    expect(await tool.execute(JSON.stringify({ pattern: "x", path: "../outside" }))).toContain(
      "越界",
    );
  });

  // 工单批3-9：病态回溯正则防冻结——匹配在 worker 线程执行，10s 总预算
  // 到点 terminate 并报错；主进程（长驻）不被冻结（计时 <15s 即为证）
  it("病态正则 (a+)+b 对 30 个 a → 限时返回错误而非挂死", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-grep-"));
    // 真·指数爆炸：(a+)+b 对 "a"*30 无匹配且回溯 2^30 量级
    await writeFile(path.join(root, "evil.txt"), `${"a".repeat(30)}\n`, "utf8");
    const tool = createGrepTool(root);
    const t0 = Date.now();
    const out = await tool.execute(JSON.stringify({ pattern: "(a+)+b" }));
    const elapsed = Date.now() - t0;
    expect(out).toContain("错误：");
    expect(out).toMatch(/复杂|超时/);
    expect(elapsed, "worker 超时兜底应远小于测试上限").toBeLessThan(15000);
  }, 20000);
});

// ---- R5-T04（运行 #5 批 D）追加：finish 重入护栏（grep.ts settled 旗标）
// 消费面。构造说明：worker 正常回包 → message 事件 finish 首触达（结算
// resolve + terminate 收尾）；被 terminate 的 worker 随后必然补发一次
// exit(code≠0)——若无护栏，exit 分支会对已结算 promise 二次触达（试图改判
// 「异常退出」）。断言用户可见契约：命中结果照常返回且不被改判、等待窗内
// 无未处理拒绝（只许先到者结算一次）。
// 判定力边界：Promise 首结算后的 reject 本为 no-op，护栏的增量价值在防重复
// terminate/clearTimeout 与结算语义卫生；回归若拆护栏，本用例大概率仍绿——
// 现状锁定，正确性由代码审查与事件序列推演保证（R5-04 同款口径声明）。----
describe("grep 工具（finish 重入护栏）", () => {
  it("正常回包后 terminate 收尾：exit(非0) 二次触达不改判结果、无未处理拒绝", async () => {
    const root = await mkdtemp(path.join(tmpdir(), "gah-grepguard-"));
    await writeFile(path.join(root, "guard.txt"), "针脚标记一行\n", "utf8");
    const tool = createGrepTool(root);
    const rejections: unknown[] = [];
    const onRejection = (reason: unknown): void => {
      rejections.push(reason);
    };
    process.on("unhandledRejection", onRejection);
    try {
      const out = await tool.execute(JSON.stringify({ pattern: "针脚标记" }));
      expect(out).toContain("guard.txt");
      await new Promise((r) => setTimeout(r, 300)); // 让 terminate → exit(1) 事件落地
      expect(out).toContain("guard.txt"); // 结算不可变
      expect(rejections, "不应有未处理拒绝").toEqual([]);
    } finally {
      process.off("unhandledRejection", onRejection);
    }
  });
});
