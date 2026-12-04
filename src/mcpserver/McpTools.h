#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>

#include <functional>

namespace goodybox {

// ============================================================
// McpTools：GoodyBox MCP 服务器的工具实现（T-074 M2 能力桥）。
//
// 每个工具 = 纯函数（参数 JSON → 结果 JSON），协议层（main.cpp）负责
// MCP 框架（initialize/tools list/call、content 包装）。文件工具同步
// 直读（单文件 MB 级以内，无需线程池）；OCR 为异步服务调用，由协议层
// 特化处理（本文件只留声明式的参数/schema）。
//
// 目录约定（唯一出口 core/paths/Paths.h，两进程同口径：
// %LOCALAPPDATA%/GoodyBox/GoodyBox）：
//   monitor/<日期>/{timeline,keys,textlog,ocrtext,clipboard}.jsonl
//   dsh/daily/<日期>.md、dsh/monthly/<yyyy-MM>.md（日历摘要链路约定路径）
// ============================================================

// MCP 工具执行结果：payload 为工具的结构化输出；isError 时协议层给
// content 标记 isError=true
struct McpToolResult
{
    QJsonObject payload;
    bool isError = false;
    // 显式双参构造：调用点的 *out = {payload, isError} 拷贝列表赋值依赖它
    //（聚合体在 MSVC 上的列表赋值口径不稳，C2679 实测）
    McpToolResult() = default;
    McpToolResult(QJsonObject p, bool e)
        : payload(p), isError(e)
    {
    }
};

// ---- 工具描述（tools/list 载荷；与 run* 一一对应） ----
// 全量（无参口径，单测沿用）；moduleId 过滤版见下方重载
QJsonArray mcpToolDescriptors();
// T-120 拆分：核心工具按模块过滤（id 空 = 全量）。模块归属见 coreToolModule
QJsonArray mcpToolDescriptors(const QString &moduleId);
// 核心工具的模块归属（T-120 拆分；非核心工具返回 nullptr）：
//   activity_daily → activity；write/read_daily|monthly_digest → digest；
//   capture_screenshot / capture_ocr_image → capture
const char *coreToolModule(const QString &name);

// ---- 工具实现 ----
// 活动数据读取（原 monitor.query 逻辑移植，流白名单防路径穿越）
McpToolResult runActivityDaily(const QString &monitorBaseDir, const QJsonObject &args);
// 日报写入（dsh 定时任务成文落 dsh 约定路径 → 日历摘要链路续命）
McpToolResult runWriteDailyDigest(const QString &dshBaseDir, const QJsonObject &args);
McpToolResult runReadDailyDigest(const QString &dshBaseDir, const QJsonObject &args);
McpToolResult runWriteMonthlyDigest(const QString &dshBaseDir, const QJsonObject &args);
McpToolResult runReadMonthlyDigest(const QString &dshBaseDir, const QJsonObject &args);
// 截图（整虚拟桌面拼图，PNG 落临时目录，返回路径供 dsh 读图/OCR）
McpToolResult runCaptureScreenshot(const QJsonObject &args);
// MCP 截图临时文件清理（runCaptureScreenshot 落盘前调用；单测直测）：
// 删除 dir 下 goodybox_mcp_capture_*.png 按文件名升序（名字内嵌 13 位毫秒
// 时间戳，字典序即时间序）最旧的 (数量-keep) 张，返回删除张数。其余文件
//（不同前缀/后缀）一律不动
int pruneMcpCaptureTempPngs(const QString &dir, int keep = 10);

// ---- 域工具扩展（T-074 M2.5「全功能交底」）：日历/代办/活动设置/收纳盒/
// 翻译/系统/截图历史/全盘秒搜/摘要索引。runDomainTool 未命中时返回 false
//（协议层回落核心工具），domainToolDescriptors 追加进 tools/list ----
QJsonArray domainToolDescriptors();
// T-120 拆分：域工具按模块过滤（id 空 = 全量；归属由注册表条目前缀派生）
QJsonArray domainToolDescriptors(const QString &moduleId);
bool runDomainTool(const QString &monitorBaseDir, const QString &dataRoot,
                   const QString &name, const QJsonObject &args, McpToolResult *out);
// 心跳触碰：每次 tools/call 由协议层调（写 dataRoot/mcp.heartbeat，失败忽略）
void touchMcpHeartbeat(const QString &dataRoot);

// MCP stdio 协议帧处理（纯函数，单测直测）：解析一条请求原文并产出应答。
// 返回 true = 需要应答，*lineOut 为应答单行 JSON（compact、不含换行）；
// 返回 false = 无应答（通知/空行）。tools = tools/list 应答用的工具全集。
// onCall = tools/call 执行回调（调用方注入心跳与分发），返回 payload 与 isError。
// 分支语义与原 main.cpp handleMessage 逐条等价：坏 JSON（非空行）→ -32700
// id=null；initialize → 协议版本回显（缺省 2025-06-18）+ capabilities.tools{}
// + serverInfo goodybox/1.0.0；notifications/ 前缀 → 无应答（initialize 先于
// 通知判断的现行顺序保持不变）；ping → 空结果；tools/list → {"tools": tools}；
// tools/call → content[0]={type:text,text:payload compact}+isError；
// 未知方法 → 非通知才回 -32601。serverName = initialize 应答的 serverInfo.name
//（T-120 拆分后各模块 server 自报 goodybox-<模块>，客户端可分辨连接对象）
bool mcpHandleFrame(const QString &line, const QJsonArray &tools,
                    const std::function<QJsonObject(const QString &name,
                                                    const QJsonObject &args,
                                                    bool *isError)> &onCall,
                    QByteArray *lineOut,
                    const QString &serverName = QStringLiteral("goodybox"));

} // namespace goodybox
