#pragma once

namespace goodybox {

// 崩溃自诊（T-051）：未处理异常 / qFatal / CRT 中止 → exe 旁 crash/ 目录写
// MiniDump + 符号化调用栈日志（函数名 + 源文件行号，Release 需 PDB，见根
// CMakeLists GOODYBOX_RELEASE_PDB）。起因：带模式 DComp 上传崩溃在用户
// 真机必现、调试器下不复现，需要无调试器干扰的现场证据；此后一切崩溃
// 自动留档，替代被 WER 上传后清空的空壳报告。
class CrashReporter
{
public:
    // 在 main 最先调用（早于 QApplication，捕获早期崩溃）；进程内幂等
    static void install();
};

// ---- 抽纯决策（D3 测试保护网）：转储/日志落点拼接与落盘放行判定。只做
// ---- 字符串拼接与空判，无任何 Win32 副作用、不经崩溃路径分配堆；用例见
// ---- tests/domain_paths.cpp（只测纯决策，不真触发崩溃、不写真实转储）

// 转储/日志落点：exe 旁 crash/ 目录 + GoodyBox-<YYYYMMDD>-<HHMMSS> 时间戳
// 文件名。缓冲 300 与实现侧 MAX_PATH(260)+40 同口径，头文件不拖 windows.h
struct CrashDumpPaths
{
    wchar_t dir[300] = {};  // crash/ 目录（供 CreateDirectoryW）
    wchar_t dump[300] = {}; // MiniDump 落点
    wchar_t log[300] = {};  // 符号化调用栈日志落点
};

// 纯决策：完整 exe 路径 + 本地时刻 → 三路落点。exePath 为空或不含反斜杠
//（GetModuleFileNameW 失败/裸文件名）→ 三路均为空 = 落盘开关关闭
CrashDumpPaths composeCrashDumpPaths(const wchar_t *exePath, int year, int month,
                                     int day, int hour, int minute, int second);

// 开关决策：落点已解析（非空）才放行写盘——preparePaths 幂等门、
// writeDump 放行、report 日志文件句柄三分支共用此判定
inline bool crashPathArmed(const wchar_t *path)
{
    return path && path[0] != L'\0';
}

} // namespace goodybox
