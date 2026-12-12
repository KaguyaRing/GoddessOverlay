# GoddessOverlay · 酒鬼女神的酒诡 游戏内修改器

DXGI `Present` Hook + Dear ImGui 的注入式游戏内覆盖层，配合 UE4SS Lua 模组
（见 [GoddessShotTrainer](https://github.com/KaguyaRing/GoddessShotTrainer) 的 `Mods/BCSTrainer`）工作。
覆盖层本身不读写游戏内存：它只把 ImGui 画进游戏画面，所有修改动作通过文件 IPC
交给 Lua 模组用 UE4SS 反射执行。

## 构建

需要 Windows + Visual Studio 2022（MSVC v143）与 CMake 3.21+。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

产物在 `build/bin/Release/`：`GoddessOverlay.dll`、`GoddessInjector.exe`。

## 使用

1. 启动游戏（默认 D3D11；无边框/窗口模式）。
2. **以管理员身份**运行 `GoddessInjector.exe`（Steam/游戏为提权进程，必须 UAC），
   或直接运行 `启动修改器.bat`。
3. `INSERT` 显示/隐藏面板；按住标题拖动。
4. 每次重启游戏后都需要重新注入一次。

## 功能

- 开关：玩家永不醉倒、玩家保持清醒、酒杯/手牌透视、硬币锁定。
- 按钮：恶魔立即醉倒、恶魔醉度拉满、金币 +1000、生命 +1、关闭全部功能。
- 醉度/等级输入、快捷预设 10/50/100/500、累加、模拟真实饮用（计入经验）。
- 酒杯度数：序号（桌上从左到右）+ 度数（0..999）+ 设置/累加/还原。
- 状态区实时显示双方醉度、金币、生命、等级、回合、手牌与酒杯明细。

## 技术要点

- 游戏实际走 D3D11（D3D12 探测返回 E_NOINTERFACE），交换链为 flip 模型：
  按 `GetCurrentBackBufferIndex()` 惰性创建 RTV（初始化时对所有 buffer 调
  `GetBuffer` 会命中正在显示的缓冲而返回 `DXGI_ERROR_INVALID_CALL`）。
- 输入：Win32 平台后端 + 子类化游戏窗口 WndProc，`WantCaptureMouse/Keyboard`
  时阻断游戏输入，每帧 `ClipCursor(nullptr)`。
- 字体：`C:\Windows\Fonts\simhei.ttf`（ChineseFull + Default + 常用符号）。

## 已知限制

- 注入器需要管理员权限；游戏更新后若 RHI 变化需重新适配。
- 曾尝试作为 UE4SS C++ 模组加载，但 UE4SS v4 会因此崩溃，故改用独立注入器。

## CI

- `.github/workflows/ci.yml`：push/PR 时编译并校验产物。
- `.github/workflows/release.yml`：打 `v*` 标签时构建并发布 Release
  （DLL + 注入器 + 启动脚本 + 许可证 + SHA256 校验）。

## 许可证

MIT，见 [LICENSE](./LICENSE)。第三方声明见 [THIRD-PARTY-NOTICES.md](./THIRD-PARTY-NOTICES.md)。
本工具仅用于单机游戏，不得用于任何联机环境。
