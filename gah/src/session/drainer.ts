// ============================================================
// 排空循环单飞（T-127 批 1-1，P-119 根修第二刀）：processQueue 有三个入口
// （入箱回调/30s 拍/冷恢复）可并发重入，配合旧「取件不认领」曾致同一条目
// 被重复执行 2~4 遍。主刀是取即认领（inbox.takeNextPending，批 1-1）；
// 本件再给排空循环本体加单飞闸——同一时刻至多一个循环在跑，并发触发直接
// 让位给在跑的那一轮。
// ============================================================

import type { WakeInbox, WakeItem } from "./inbox.ts";

export function createDrainer(
  inbox: WakeInbox,
  runOne: (item: WakeItem) => Promise<void>,
): () => Promise<void> {
  let draining = false;
  return async (): Promise<void> => {
    if (draining) return; // 单飞闸：并发触发让位（在跑的那轮会取走全部到期件）
    draining = true;
    try {
      for (;;) {
        const item = inbox.takeNextPending();
        if (!item) break;
        await runOne(item);
      }
    } finally {
      draining = false;
    }
  };
}
