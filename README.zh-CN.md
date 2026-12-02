# Velo

[English](README.md) | **简体中文**

Velo 是一个构建在 Chromium content 层之上的**多平台通讯内核**。所有业务逻辑——
认证、信令、聊天、文件传输——都位于平台无关的纯 C++ 内核中；Android 只是它的
第一个平台壳，Windows 客户端在计划中。

> **状态：** 非商用个人项目，持续开发中。
> 在把它当作生产软件评判之前，请先阅读[注意事项](#注意事项)。

## 概览

Velo 以浏览器的方式嵌入 Chromium 的 **content 层**，并在其上构建通讯栈：

- **完整的 content embedder** —— 浏览器进程引导、多进程沙箱 Renderer、
  GPU 进程、DevTools 远程调试，以及承载应用内网页视图的最小
  `WebContents` 界面。
- **邀请制账号** —— 服务端发放凭证、首次登录强制改密、多设备会话管理、
  服务端吊销（WebSocket close code `4001` 触发统一登出）。
- **实时文字消息** —— 单条持久化 WebSocket 信令通道：首帧认证、心跳与
  指数退避重连、乐观 UI + 服务端 ACK 确认、频道级序列号、增量历史同步、
  离线发件箱幂等重发。
- **可断点续传的文件传输** —— 分片上传（服务端偏移续传）；下载支持
  `Range`/`If-Range` 断点续传、SHA-256 校验，本地缓存按容量/TTL 淘汰，
  并理解文件**变体**（original / thumb / preview）。
- **平台无关的内核** —— 业务逻辑不与平台相关，平台侧仅负责基本UI和必要的平台相关特性

## 架构

```
velo/
├── app/            应用级上下文
├── core/           平台无关内核
│   ├── services/   认证、信令、事件总线、传输接口
│   └── chromium/   Chromium 实现：content embedder、HTTP/WebSocket/文件传输
├── features/       上层产品特性：room、messaging、upload、download
├── platform/       Android 壳：UI、JNI 桥、SQLite 存储、安全存储
└── observability/  日志系统
```

项目尽量不对chromium侧做更改，若有更改将以git patch形式保存到velo目录下。
能力都以接口形式在启动时注入。同一套 C++ 内核计划服务未来的 Windows 客户端。

## 环境要求

Velo **不是独立仓库**——它是放在 Chromium checkout 内部的源码树：

| 项 | 值 |
|---|---|
| Chromium 基线 | `145.0.7632.218`（`baseline/m145.0.7632.218`） |
| 基线 commit | `d864cf709544129e9a4f101247d08628a864dcc5` |
| 构建工具 | Chromium `depot_tools`（加入 PATH） |
| Android SDK / NDK / JDK | 由 Chromium 的 `install-build-deps` 提供 |

## 获取代码

```bash
# 在已有的 Chromium checkout 内（src/ 已同步到基线版本）：
# 因此拉取velo代码前你需要准备好chromium仓库
git clone https://github.com/SDU-xuzhimo/velo-kernel.git <chromium>/src/velo
```

需要一个很小的 Chromium 侧hook：在 checkout 根目录的 `BUILD.gn` 末尾追加
`group("velo")`，让 `//velo:velo_apk` 进入 GN 依赖图。把它保存在你
Chromium checkout 的本地分支上即可，不需要推送到任何地方。

## 构建

```bash
export PATH="<chromium>/depot_tools:$PATH"
cd <chromium>/src

gn gen out/velo-release \
  --args='target_os="android" target_cpu="arm64" is_debug=false dcheck_always_on=true'

autoninja -C out/velo-release velo_apk
```

首次全量构建需要数小时；`velo/` 内代码的增量构建只需几分钟。
`out/` 下的构建产物永不提交。

## 安装与运行

```bash
# 安装到已连接的设备/模拟器：
<chromium>/src/velo/scripts/install-apk.sh

# 将客户端指向本地开发服务器：
adb reverse tcp:8787 tcp:8787
```

应用期望一个在 `8787` 端口提供 HTTP + WebSocket 服务的 Velo 服务端
（`/auth/*`、`/ws`、`/files/*`）。服务端在独立仓库维护，不属于本源码树；
客户端的服务器地址可在运行时配置（本地开发默认 `127.0.0.1:8787`）。

## 文档

设计纪要与笔记位于 [`docs/`](docs/)：

- [`docs/velo_discuss.html`](docs/velo_discuss.html) —— 最初的设计讨论
- [`docs/learning/`](docs/learning/) —— Android embedder、JNI、网络栈笔记

## 注意事项

Velo 是非商用个人项目，当前的安全边界如下：

- 消息经服务器明文中转（TLS 仅保护传输层）——**没有端到端加密**。
- 本地消息数据库尚未加密。
- 账号为邀请制；密码重置由运营者执行。

请勿将其用于需要对服务器运营者保密的通讯场景。

## 许可证

BSD 风格，见 [LICENSE](LICENSE)。Copyright 2026 The Velo Authors.

Velo 是独立的个人项目，与 The Chromium Project 无隶属关系，亦未获其背书。
