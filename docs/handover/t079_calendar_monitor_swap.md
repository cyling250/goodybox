# T-079 细档：换显示器后桌面日历永久消失——根因与修复

> 执行智能体：Agent_20261129190500 ｜ 2026-11-29 ｜ 关联坑：P-076 / P-077

## 1. 现象与取证

用户 11-27 更换显示器（1920×1080@150% → 2560×1600@150%，单屏换单屏）后桌面日历消失，
11-29 18:47 报障。当时 GoodyBox.exe（11-23 构建，PID 22660）自 11-26 23:40 起持续运行。

取证手段（temp_scripts/script_20261129_190500.py，ctypes 直读共享段 + DLL 日志）：

- 共享段 `Local\GoodyBoxDesktopShared_v4` 实际大小 16,592,896 B = **旧 1920×1080 档**，
  头部 width=1920 height=1080 ready=1 seq=83——宿主重建画布从未成功；
- 头部 slot0 = **(257,0)-(2560,1600)**——面板侧换屏自适应已按新屏改形并提交过头部，
  矩形本身已漂移（见 P-077），且远大于 1920×1080 画布；
- `%TEMP%\GoodyBoxCalendarHook.log`（UTF-16LE）最后一行 **`AlphaBlend failed 87`**，
  时间 2026-11-27 10:29（换屏当天），此后无任何新日志；
- DLL 消息窗句柄 0x106D2 与 11-26 注入时一致、SHELLDLL_DefView 0x101C4 未重建——
  explorer 未重启，注入链完好，问题全在渲染链数据面。

## 2. 死亡链（根因）

1. 换屏 → 看门狗（2s）检测 `vdesk != m_screen` → **先把 m_screen 改成新并集** →
   `m_canvas.create(2560,1600)`；
2. 命名段尺寸由首个创建者固定，explorer 侧 DLL 长期持有映射——`CreateFileMappingW`
   以更大尺寸请求同名段时**静默返回旧 16.6MB 段**（ERROR_ALREADY_EXISTS 被忽略）；
3. 帧 1 的 CreateDIBSection 偏移 4096+16,384,000=16,388,096，加位图 16,384,000 越出
   段尾 16,592,896 → 创建失败 → 回滚 → 画布 dispose 残留**无效态**；
4. 下一轮看门狗：`vdesk == m_screen`（已被改）且 `m_canvas.isValid()==false`——
   两个条件把拓扑分支**永久短路**，无重试、无 StopDock、无告警 → 日历死刑；
5. 面板侧换屏自适应先于看门狗跑完（防抖 200ms < 2s），把漂移矩形
   (257,0)-(2560,1600) 提交进头部；此后 DLL 每次擦除用 1920×1080 源 DIB blend
   越界源矩形 → **AlphaBlend 87 拒画**（once-guard 只记第一条）——连"旧内容兜底
   显示"都失效。

## 3. 修复（4 处，20261129a）

| 文件 | 修复 |
|---|---|
| `src/ui/shared/DesktopSurfaceHost.cpp` 看门狗拓扑分支 | create 成功才更新 m_screen；失败走 `m_stopDock()` 请 explorer 释放旧段，下轮看门狗自动重试；成功后 `startDock()` 重挂钩子（旧段可能已换新对象，DLL 须重开映射）。与 startDuty 的 BUG-02 舞步同源收敛 |
| `src/ui/shared/DesktopSurfaceHost.cpp` commitSurface | 槽矩形写入前 `intersected(画布矩形)` 钳制——协议边界保证槽矩形 ≤ 位图 |
| `src/hook/calendar_hook.cpp` BlendSlot | 源矩形钳进 g_bmpW/g_bmpH，空则返回——即使头部来坏矩形也只画画布内部分，不再 87 整链哑火；build 标记升 20261129a |
| `src/ui/calendar/CalendarPanel.cpp` onDprChanged | 删函数内自缩放，矩形换算收敛到 clampSettings 唯一出口（原实现与 clampSettings 的 savedDpr→curDpr 换算叠加成 ×factor²，见 P-077） |

## 4. 验证

- 杀 GoodyBox → `cmake --build build --config Release` 重建（exe/DLL 19:15）→
  ctest 全绿（domain_tests 1/1）；
- 重启 GoodyBox → 探针复验：段 32,772,096 B（新 2560×1600 档）、头部 w=2560 h=1600
  ready=1 seq=2、slot0=(108,0)-(1278,945)（= settings.json 原位）、双帧槽中心有像素；
- DLL 日志：新宿主 StartDock → `mapped shared header w=2560 h=1600` →
  `dib created x2 2560 x 1600 (build 20261129a clamp+slots)`，无 AlphaBlend 失败；
- 注：重启恢复走的是 startDuty 既有 BUG-02 路径（该路径本就有 StopDock+重试）；
  本次根修的是**运行中换屏**的看门狗路径——下次用户换显示器/改分辨率即可真机回归，
  预期表现：日历消失 2~4s 后自动回来（StopDock→重建→重挂一轮）。

## 5. 遗留

- 看门狗成功路径重挂后，面板 renderer 不随屏几何重建（onDutyStarted 仅 !m_renderer
  才建）——沿用 T-076 以来现状，未发病（面板矩形来自 settings，画布内容按 settings
  绘制）；遗留候修条目保持 P3。
- 复合事件风暴（换屏+缩放同时）下 onScreenLayoutChanged（屏比率）与 clampSettings
  （dpr 比率）的触发次序仍会导致最终矩形有差（次序依赖），但两层各只跑一次、
  结果被屏内钳制兜底，不再滚出巨型坏矩形。
