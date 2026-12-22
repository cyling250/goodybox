import { describe, expect, it } from "vitest";
import { mkdtempSync, existsSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import {
  archiveMemoryNote,
  buildWorkspaceL0PromptSection,
  ensurePersonalWorkspace,
  extractL0Summary,
  listMemorySnapshots,
  listWorkspaceFiles,
  moveWorkspaceNote,
  pinMemoryRule,
  readMemoryNote,
  readWorkspaceNote,
  rollbackMemorySnapshot,
  saveMemoryNote,
  saveWorkspaceNote,
  searchPersonalKnowledge,
} from "../src/memory/workspace.ts";
import { ensureMemorySeed } from "../src/memory/seed.ts";

describe("personal workspace & anti-decay memory governance", () => {
  it("scaffolds 4 anti-mess folders, extracts L0 summaries, moves collision-safely, and rejects traversal", () => {
    const home = mkdtempSync(path.join(tmpdir(), "gah-ws-"));
    const root = ensurePersonalWorkspace(home);
    expect(existsSync(path.join(root, "00_Inbox"))).toBe(true);
    expect(existsSync(path.join(root, "10_Projects"))).toBe(true);
    expect(existsSync(path.join(root, "20_Wiki"))).toBe(true);
    expect(existsSync(path.join(root, "99_Archive"))).toBe(true);
    expect(existsSync(path.join(root, "RULES.md"))).toBe(true);

    expect(extractL0Summary("\n<!-- comment -->\n# 项目周报模板\n正文")).toBe("项目周报模板");

    // 写入与重名安全移动
    const s1 = saveWorkspaceNote(home, "00_Inbox", "meeting", "# 需求评审纪要\n确定下周上线 E2EE。");
    expect(s1.ok).toBe(true);
    expect(s1.name).toBe("meeting.md");

    const l0 = buildWorkspaceL0PromptSection(home);
    expect(l0).toContain("workspace/00_Inbox/meeting.md：需求评审纪要");

    const m1 = moveWorkspaceNote(home, "00_Inbox", "meeting.md", "20_Wiki");
    expect(m1.ok).toBe(true);
    expect(m1.newName).toBe("meeting.md");

    // 同名再次移入 Wiki 自动避让成 meeting-2.md，绝不覆盖
    saveWorkspaceNote(home, "00_Inbox", "meeting.md", "# 第二份评审纪要\n补充移动端热更新。");
    const m2 = moveWorkspaceNote(home, "00_Inbox", "meeting.md", "20_Wiki");
    expect(m2.ok).toBe(true);
    expect(m2.newName).toBe("meeting-2.md");

    const listed = listWorkspaceFiles(home);
    expect(listed.folders.find((f) => f.id === "20_Wiki")?.count).toBe(2);
    expect(readWorkspaceNote(home, "20_Wiki", "meeting-2.md").content).toContain("移动端热更新");

    // 路径穿越与非法目录拒止
    expect(readWorkspaceNote(home, "00_Inbox", "../RULES.md").ok).toBe(false);
    expect(saveWorkspaceNote(home, "bad_dir", "x.md", "hi").ok).toBe(false);
  });

  it("supports pin rule, auto-snapshot edit, archive, rollback, and local cross-folder search", () => {
    const home = mkdtempSync(path.join(tmpdir(), "gah-mem-"));
    ensureMemorySeed(home);
    ensurePersonalWorkspace(home);

    // 置顶长期铁律进 MEMORY.md 前 200 行
    const pinned = pinMemoryRule(home, "周报输出统一用三段要点列表，不超过 200 字");
    expect(pinned.ok).toBe(true);
    const memText = readMemoryNote(home, "MEMORY.md").content;
    expect(memText).toContain("## 长期铁律（置顶）");
    expect(memText).toContain("周报输出统一用三段要点列表");

    // 保存主题记忆 + 自动快照 + 归档防硬删
    const saved = saveMemoryNote(home, "project-alpha.md", "# Alpha 项目\n使用自建同步服务 8443 端口同步。");
    expect(saved.ok).toBe(true);
    expect(listMemorySnapshots(home).length).toBeGreaterThan(0);

    // 跨 memory/ + workspace/ 本地检索
    saveWorkspaceNote(home, "10_Projects", "sync-ops.md", "# 同步服务运维\n8443 端口启用 TLS 1.3 与 fail2ban。");
    const hits = searchPersonalKnowledge(home, "同步 8443");
    expect(hits.length).toBe(2);
    expect(hits[0].snippet).toContain("8443");

    // 归档主题记忆（保留不可变历史）
    const arch = archiveMemoryNote(home, "project-alpha.md");
    expect(arch.ok).toBe(true);
    expect(existsSync(path.join(home, "memory", "project-alpha.md"))).toBe(false);
    expect(existsSync(path.join(home, "memory", "archive", arch.archivedAs!))).toBe(true);

    // MEMORY.md 主档不可误归档
    expect(archiveMemoryNote(home, "MEMORY.md").ok).toBe(false);

    // 快照一键回滚（恢复到改写/归档前）
    const snaps = listMemorySnapshots(home);
    const oldest = snaps[snaps.length - 1];
    const rb = rollbackMemorySnapshot(home, oldest);
    expect(rb.ok).toBe(true);
    expect(readFileSync(path.join(home, "memory", "MEMORY.md"), "utf8")).not.toContain("周报输出统一用三段要点列表");
  });
});
