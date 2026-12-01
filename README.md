# Velo

基于 Chromium 的 Android 原生通讯应用（学习项目）。

本仓库就是 **Velo 源码树**，直接放在 Chromium checkout 的 `src/velo/` 下使用。Chromium 侧的集成改动不在这里，见下文「Chromium 侧改动」。

## 基线

| 项 | 值 |
|---|---|
| Chromium 版本 | `145.0.7632.218` |
| commit | `d864cf709544129e9a4f101247d08628a864dcc5` |
| baseline tag | `baseline/m145.0.7632.218` |

## 放置位置

```bash
# 首次：把本仓库克隆到 Chromium checkout 的 src/velo
git clone git@github.com:SDU-xuzhimo/velo-kernel.git <chromium>/src/velo
```

之后在 `src/velo` 里直接 `git add/commit/push/pull` 即可，无需额外同步步骤。

## Chromium 侧改动

本仓库只含 Velo 源码。Velo 需要的 Chromium 集成改动都保存在 **Chromium checkout 的本地分支 `chromium-main`**（只在本地，不推送到这里，也不推送到上游）：

- `//BUILD.gn` 末尾的 `group("velo")`（让 `//velo:velo_apk` 进入 GN 图，必需）；
- 本机 AMD Zen5/WSL2 的 JDK C2/AVX 绕过（可选）。

更新 velo 源码后，Chromium 侧一般不需要改动；只有新增需要从 GN 根可达的 target、或改构建参数时才动 `chromium-main`。

## 目录

```
.
├── BUILD.gn                     # //velo 构建入口（velo_apk / pak / locales）
├── app/                         # 组合根：运行时与业务生命周期装配
│   └── runtime/                 # VeloRuntime（Application 持有，进程级）
├── core/                        # 纯 core，不含平台 UI
│   ├── services/                # 业务无关服务
│   │   ├── auth/                # 认证协议/传输抽象（HttpTransport）
│   │   └── event/               # EventDispatcher
│   └── chromium/                # Chromium 集成
│       ├── embedder/            # Content embedder（main_delegate / browser_main_parts / ...）
│       └── network/             # 应用级 HTTP（URLLoader）与 WebSocket
├── features/                    # 产品业务（按需创建）：room / messaging / voice / screen
├── platform/                    # 平台实现
│   └── android/
│       ├── identity/            # device_id 等设备身份持久化
│       ├── jni/                 # JNI、version script、Java runtime facade
│       ├── res/                 # network_security_config / data_extraction_rules
│       └── ui/                  # Activity / Application / View delegate
├── observability/               # 横向能力
│   └── logging/                 # VLog C++ 核心 + Chromium log 桥接 + Java facade
├── config/                      # 构建 args.gn
├── docs/
└── scripts/install-apk.sh       # 拷贝 + adb 安装
```

## 认证与会话（A0）

- Chromium 与 Velo Runtime 由 `VeloApplication` 持有（进程级）；Activity 重建不重启 Runtime，
  `VeloRuntime.getState()` 供 UI 恢复状态。
- `device_id` 每个安装实例固定，持久化在 `platform/android/identity`，与登录态解耦。
- 认证传输抽象为 `core/services/auth/HttpTransport`，后续由 `core/chromium/network` 实现。
- 认证凭证禁止备份；仅 debug 构建放行本机明文 HTTP，配置见 `platform/android/res/xml/`。
- Token/密码不得写入日志；`observability/logging/log_redaction` 提供脱敏工具。

## 认证调试（A2）

- 启动 dev server（独立目录 `~/chromium-dev/velo-server`）：
  `npm run dev`（监听 `127.0.0.1:8787`）
- 设备联调：`adb reverse tcp:8787 tcp:8787`
- 通过 Intent extras 触发认证（无需正式 UI）：
  ```bash
  adb shell am start -n org.chromium.velo/.ui.NewPageActivity \
    --es velo_auth_mode login \
    --es velo_auth_username demo_user \
    --es velo_auth_password password123
  ```
  当前 UI 仅保留 `velo_auth_mode=login` 调试入口。
- 事件：`auth.state` / `auth.user` / `auth.error`；Token 不会出现在事件或日志中。
- 凭证加密存储在 app 私有目录 `files/session.bin`（Android Keystore AES/GCM）。
- A3 起：启动先进入登录/注册页；`logged_in` 后才显示主 Tab；「我的」可退出登录；
  `restoring` / `authenticating` / `logging_out` 期间表单禁用，`network_unavailable` 提供重试。
- A4 起：登录后自动建立 WebSocket 并以首帧 `auth.login` 认证；`signaling.state` 事件；
  服务端吊销 session 时 close `4001`，客户端统一登出。暂不做心跳/重连。
- A5 起：「我的」页支持设备列表、指定设备下线、在所有设备退出、修改密码。

## 构建

```bash
export PATH="<chromium>/depot_tools:$PATH"
cd <chromium>/src
gn gen out/velo-release --args='target_os="android" target_cpu="arm64" is_debug=false dcheck_always_on=true'
autoninja -C out/velo-release velo_apk
```

## 在 Android Studio 中查看代码

本工程使用 GN/Ninja 构建，不是 Gradle 工程；Android Studio 的 Gradle Sync 只用于索引、
跳转和布局预览，不能用 Gradle 编译 APK。

生成 IDE 工程：

```bash
velo/scripts/android-studio.sh
```

然后用 Android Studio 打开：

```text
out/velo-release/gradle
```

首次 Sync 前确认 `Settings > Build, Execution, Deployment > Build Tools > Gradle`
中的 Gradle JDK 选择 Android Studio 自带的 JBR 17。生成脚本也会尝试写入
`org.gradle.java.home`。

编译、安装和启动仍然使用：

```bash
autoninja -C out/velo-release velo_apk
adb install -r out/velo-release/apks/Velo.apk
adb shell am start -n org.chromium.velo/.ui.NewPageActivity
```

新增 Java / 资源文件会出现在生成工程已有的源码目录中；如果新增了 GN target、
依赖或新的源码根目录，需要重新运行 `velo/scripts/android-studio.sh`。

## 安装到模拟器/真机

```bash
<chromium>/src/velo/scripts/install-apk.sh
```

> 构建产物 `out/` 永远不要提交。
