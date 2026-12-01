## 📋 需求单：E 盘全新重建（goodybox 旧目录退场）

**一句话目标**：删除 E:\goodybox 旧克隆，全新拉取 cyling250/goodybox 到 E:\goodybox 并重建 Release。
**场景**：其他/未分类——环境重建操作。
**交付物**：`E:\goodybox\build\Release\GoodyBox.exe`（含 tools/qt 与 tools/rapidocr 就位）。
**关键约束**：境外下载全走 17890 代理；不装系统级工具；脚本自管 .venv（uv）。
**验收标准**：CMake configure + Release 编译零错误，产出 GoodyBox.exe。
**AI代决假设**：① 跳过可选的 install_zxing.py；② 不跑 ctest（编译通过即验收，测试待用户需要时再跑）；③ 快速依赖安装用官方脚本原样执行（内含便携 7z，仅落 temp_scripts/，不进系统）。
