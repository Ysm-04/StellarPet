# StellarPet 构建与打包指南（开发者向）

本指南面向希望从源码编译、打包发布或构建独立扩展组件的开发者。普通用户直接下载 Releases 成品压缩包或安装程序即可双击运行，无需搭建任何开发环境。

---

## 1. 开发环境要求

- **操作系统**：Windows 10 / Windows 11 64 位
- **编译器**：MSVC 2019 / 2022 (x64) 或 MinGW 11.2.0 (x64)
- **框架与构建工具**：
  - Qt `6.5.3`（模块：`Core`、`Gui`、`Widgets`、`Network`、`Multimedia`；及同版本 `qtimageformats` 源码用于构建静态 libwebp 插件）
  - CMake `3.20+`
  - Ninja
  - Inno Setup `6` / `7`（仅生成 `.exe` 安装器时需要）

---

## 2. 准备 WebP 运行时插件

本仓库默认字符动画及多款角色扩展包使用无损 Animated WebP。正式打包前需为匹配的 Qt Kit 构建链接固定版本 `libwebp 1.6.0` 的 `qwebp.dll`（脚本会校验源码归档 SHA256，不污染全局 Qt Kit）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build_webp_plugin.ps1 `
  -QtKit D:/Qt/6.5.3/msvc2019_64 `
  -QtImageFormatsSource D:/Qt/6.5.3/Src/qtimageformats `
  -CMakePath D:/Qt/Tools/CMake_6_4/bin/cmake.exe `
  -NinjaPath D:/Qt/Tools/Ninja/ninja.exe
```

默认产物输出至 `build/webp-runtime/bundle/`；存在该目录时，CMake 构建主程序会自动将其部署至输出目录的 `imageformats/`。

---

## 3. 源码构建

在 x64 Visual Studio 开发终端（已执行 `vcvars64.bat`）下配置并编译 Release：

```powershell
cmake -S . -B build/release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=D:/Qt/6.5.3/msvc2019_64

cmake --build build/release --parallel
```

构建完成后产出：
- `StellarPet.exe`：主程序（Windows GUI 子系统）
- `StellarPetBridge.exe`：外部编程 Agent Hook 桥接器（控制台子系统）
- `StellarPetCharacterStudio.exe` / `StellarPetCharacterTool.exe`：独立角色制作工坊 GUI / CLI（配置 `-DPET_BUILD_CHARACTER_STUDIO=OFF` 可仅构建桌宠主程序与桥接器）

---

## 4. 打包、依赖校验与生成安装器

在完成 Release 构建后运行打包脚本（自动调用 `windeployqt`、复制 MSVC/MinGW 运行库与资源、生成 `deployment-report.json`，并经由 `tools/verify_release.ps1` 在**清空开发 PATH** 的隔离环境下实测启动、WebP 与 H.264 透明视频自检）：

```powershell
# 仅生成便携目录与 .zip 压缩包（zip 包默认写入 portable.flag）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package_release.ps1 `
  -ExePath build/release/StellarPet.exe `
  -WindeployQtPath D:/Qt/6.5.3/msvc2019_64/bin/windeployqt.exe

# 同时编译 Inno Setup 安装程序（需在 VS 开发终端或传 -MsvcRuntimeDir）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package_release.ps1 `
  -ExePath build/release/StellarPet.exe `
  -WindeployQtPath D:/Qt/6.5.3/msvc2019_64/bin/windeployqt.exe `
  -BuildInstaller `
  -InstallerOutputDir release_packages
```

若需单独复查已解压的发布目录：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify_release.ps1 `
  -PackageRoot "dist/StellarPet-0.5.0-windows-x64"
```

---

## 5. 独立角色工坊作者包打包

角色工坊（`StellarPetCharacterStudio`）与普通桌宠发布包分离分发，作者包内自带固定版本的 FFmpeg / ffprobe 与开源源码锁（`tools/author/encoder-sources.json`）。在纯 ASCII 且无空格的路径下通过 Git Bash + MinGW 构建编码器并打包：

```powershell
# 1. 构建并校验固定版本编码器依赖包
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build_character_encoder.ps1 `
  -BuildDirectory D:/stellar_encoder_build

# 2. 打包角色工坊作者包（并在空开发 PATH 下运行 self-check）
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package_character_studio.ps1 `
  -BuildDirectory build/release `
  -EncoderDirectory D:/stellar_encoder_build/bundle `
  -WindeployQtPath D:/Qt/6.5.3/msvc2019_64/bin/windeployqt.exe `
  -MsvcRuntimeDir "D:/vs2022/VC/Redist/MSVC/<version>/x64/Microsoft.VC143.CRT" `
  -WebpRuntimeDir build/webp-runtime/bundle `
  -OutputDirectory dist/StellarPet-CharacterStudio-0.5.0-windows-x64
```

---

## 6. 准备公开仓库干净副本

若需从开发目录同步干净源码树至公开 Git 仓库（自动排除构建缓存、测试报告、`build/`、`dist/`、`release_packages/`、本地配置与临时日志，并在 `docs/` 中仅放行公开规范文档）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/prepare_github_export.ps1 `
  -OutputDir D:\StellarPet-github-export
```

---

## 相关公开文档

- 项目主页与功能总览：[README.md](../README.md)
- 安装与日常使用说明：[使用说明.md](../使用说明.md)
- 角色包 v2 格式规范：[docs/character-package-v2.md](../docs/character-package-v2.md)
- 角色工坊使用与命令行配方：[docs/character-studio.md](../docs/character-studio.md)
