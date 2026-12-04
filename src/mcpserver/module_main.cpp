// ============================================================
// 模块 server 薄入口（T-120 拆分）：模块 id 由 CMake 编译期注入
//（GOODYBOX_MCP_MODULE，裸 token 经两级宏字符串化），作为运行时参数传入
// McpModules.cpp 公共泵——宏只在本编译单元生效，静态库实现拿不到。
// 9 个模块 exe（goodybox_mcp_calendar/todo/…）共用本文件。
// ============================================================

#include "McpModules.h"

#define GOODYBOX_MCP_STR2(x) #x
#define GOODYBOX_MCP_STR(x) GOODYBOX_MCP_STR2(x)

int main(int argc, char *argv[])
{
    return goodybox::runMcpServerModule(GOODYBOX_MCP_STR(GOODYBOX_MCP_MODULE), argc, argv);
}
