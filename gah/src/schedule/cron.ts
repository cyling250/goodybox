// ============================================================
// CRON 五段解析器（T-109 第三批，用户自定义自动化任务）：零依赖手写。
// 五段=分 时 日 月 周；支持 * / 数字 / a-b 区间 / a-b/n 步进 / a,b 列表、
// */n；周字段 0 与 7 都是周日。日+周同时受限时取或（标准 cron 语义）。
// ============================================================

export interface CronParts {
  minutes: number[];
  hours: number[];
  daysOfMonth: number[];
  months: number[];
  daysOfWeek: number[];
  domRestricted: boolean;
  dowRestricted: boolean;
}

const RANGES: Array<[string, number, number]> = [
  ["min", 0, 59],
  ["hour", 0, 23],
  ["dom", 1, 31],
  ["mon", 1, 12],
  ["dow", 0, 7],
];

function parseField(field: string, kind: string, lo: number, hi: number): number[] {
  const out = new Set<number>();
  for (const part of field.split(",")) {
    const stepMatch = /^(\*|\d+(?:-\d+)?)\/(\d+)$/.exec(part);
    let rangePart = part;
    let step = 1;
    if (stepMatch) {
      rangePart = stepMatch[1];
      step = Number(stepMatch[2]);
      if (step <= 0) throw new Error(`cron ${kind} 步进须为正数：${part}`);
    }
    let loV = lo;
    let hiV = hi;
    if (rangePart !== "*") {
      const m = /^(\d+)(?:-(\d+))?$/.exec(rangePart);
      if (!m) throw new Error(`cron ${kind} 字段不合法：${part}`);
      loV = Number(m[1]);
      hiV = m[2] !== undefined ? Number(m[2]) : loV;
      if (kind === "dow" && hiV === 7) hiV = 7; // 0/7 都允许，7 视作 0
      if (loV < lo || hiV > hi || loV > hiV) {
        throw new Error(`cron ${kind} 字段越界：${part}（允许 ${lo}-${hi}）`);
      }
    }
    for (let v = loV; v <= hiV; v += step) {
      const norm = kind === "dow" && v === 7 ? 0 : v;
      out.add(norm);
    }
  }
  if (out.size === 0) throw new Error(`cron ${kind} 字段为空`);
  return [...out].sort((a, b) => a - b);
}

export function parseCron(expr: string): CronParts {
  const fields = expr.trim().split(/\s+/);
  if (fields.length !== 5) {
    throw new Error(`cron 表达式须为五段（分 时 日 月 周）：${expr}`);
  }
  const [min, hour, dom, mon, dow] = fields;
  const parts: CronParts = {
    minutes: parseField(min, "min", 0, 59),
    hours: parseField(hour, "hour", 0, 23),
    daysOfMonth: parseField(dom, "dom", 1, 31),
    months: parseField(mon, "mon", 1, 12),
    daysOfWeek: parseField(dow, "dow", 0, 7),
    domRestricted: dom !== "*",
    dowRestricted: dow !== "*",
  };
  return parts;
}

/** 时刻是否命中（本地时区）；dom 与 dow 都受限时取或（标准语义） */
export function cronMatches(expr: string, date: Date): boolean {
  const p = parseCron(expr);
  if (!p.minutes.includes(date.getMinutes())) return false;
  if (!p.hours.includes(date.getHours())) return false;
  if (!p.months.includes(date.getMonth() + 1)) return false;
  const domHit = p.daysOfMonth.includes(date.getDate());
  const dowHit = p.daysOfWeek.includes(date.getDay());
  const dayOk = p.domRestricted && p.dowRestricted
    ? domHit || dowHit
    : p.domRestricted
      ? domHit
      : p.dowRestricted
        ? dowHit
        : true;
  return dayOk;
}

/** 表达式语法是否合法（T-116 内置三件套 CRON 化：web 端校验用） */
export function cronValid(expr: string): boolean {
  try {
    parseCron(expr);
    return true;
  } catch {
    return false;
  }
}
