# 自建同步服务端 CA 证书（不入库）

将你的自建同步服务 CA 公钥（PEM 格式）复制到 `%LOCALAPPDATA%\GoodyBox\GoodyBox\sync\ca.crt`，或在「设置 → 同步」中指定 CA 证书路径，即可开启 HTTPS 证书钉扎。

> 本目录中的 `*.crt` / `*.pem` 已加入 `.gitignore`，防止私有服务器信息误提交至公共仓库。
