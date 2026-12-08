// ============================================================
// 通用对象级截断（R5-09 自 obs.ts capValue 先例提取共享）：字符串超限加
// 尾标「…[截断]」、数组截前 50 项、深度 3 内浅递归。events 入库（main.ts
// captureRunEvent）与 feed 落盘（obs.ts record）共用同一口径——先截对象
// 再 stringify，下游 DB/JSONL 恒收合法 JSON，不再出现「对 stringify 产物
// 字符串切片产出非法 JSON」一类炸裂面（动态页 /run-events 曾因此整 run 400）
// ============================================================

/** 字符串字段截断（浅递归，深度 3 内）；非容器原样返回。cap 由调用方给定
 * （obs PAYLOAD_CAP 与 events EVENT_DATA_CAP 当前同为 4000，口径各自独立演进） */
export function capValue(value: unknown, cap: number, depth = 0): unknown {
  if (typeof value === "string") {
    return value.length > cap ? value.slice(0, cap) + "…[截断]" : value;
  }
  if (depth >= 3 || value === null || typeof value !== "object") return value;
  if (Array.isArray(value)) return value.slice(0, 50).map((v) => capValue(v, cap, depth + 1));
  const out: Record<string, unknown> = {};
  for (const [k, v] of Object.entries(value as Record<string, unknown>)) {
    out[k] = capValue(v, cap, depth + 1);
  }
  return out;
}
