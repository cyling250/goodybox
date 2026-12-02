import { defineConfig } from "vitest/config";

export default defineConfig({
  test: {
    include: ["test/**/*.test.ts"],
    // 每测试文件独立进程，互不拖累（网关/会话用例都落临时目录）
    pool: "forks",
    testTimeout: 15000,
  },
});
