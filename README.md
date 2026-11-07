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
- `tools/gritsettings/resource_ids.spec` 里为 `velo/browser/resources/diagnostics/resources.grd` 分配起始资源 ID（阶段 4 WebUI 必需）；
- 本机 AMD Zen5/WSL2 的 JDK C2/AVX 绕过（可选）。

更新 velo 源码后，Chromium 侧一般不需要改动；只有新增需要从 GN 根可达的 target、或改构建参数时才动 `chromium-main`。

## 目录

```
.
├── BUILD.gn                 # //velo 的构建入口（velo_apk 等）
├── core/                    # 纯 C++：VeloRuntime / EventDispatcher
├── android/                 # JNI 桥 + Java + Manifest
├── config/                  # 构建 args.gn
├── docs/
└── scripts/install-apk.sh   # 拷贝 + adb 安装
```

## 构建

```bash
export PATH="<chromium>/depot_tools:$PATH"
cd <chromium>/src
gn gen out/velo-release --args='target_os="android" target_cpu="arm64" is_debug=false dcheck_always_on=true'
autoninja -C out/velo-release velo_apk
```

## 安装到模拟器/真机

```bash
<chromium>/src/velo/scripts/install-apk.sh
```

> 构建产物 `out/` 永远不要提交。
