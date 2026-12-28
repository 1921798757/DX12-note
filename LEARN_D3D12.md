# D3D12 场景化实战学习手册

> 本手册专为已有 **X_Jun `DirectX11-With-Windows-SDK`** 基础、希望通过**直接阅读可运行源码**快速掌握 **DirectX 12** 的学习者编写。  
> 全部 **8 大应用场景** 已完成并通过 `Debug|x64` / `Release|x64` 双配置零警告编译。

---

## 1. 快速上手与快捷键

用 Visual Studio 2022 打开 [D3D12.sln](D3D12.sln)，选择 **`Debug | x64`**，直接按 `F5` 运行。

### 全局快捷键
| 按键 | 功能 |
| :--- | :--- |
| `1` ~ `8` | 实时切换 8 大场景（内部自动 `FlushGPU()` 并安全释放旧场景资源） |
| `R` | **热重载当前场景**（改完 `.hlsl` 着色器不用重新编译 C++，按 `R` 立刻生效！） |
| `Space` | 暂停 / 恢复当前场景动画 |
| `T` / `F` | 场景专属教学对比开关（详见第 5 节各课说明，状态实时显示在窗口标题栏） |
| `F11` | 切换无边框全屏 |
| `ESC` | 退出程序（Debug 下退出时自动调用 `ReportLiveObjects` 检查 COM 泄漏） |

### 断点单步 & Git 里程碑习惯
* **启动直达某一课**：修改 [main.cpp](main.cpp) 顶部的 `constexpr int kDefaultLesson = 1;`（改为 `1`~`8`）。
* **Git 按课回溯**：本仓库从 Phase 1 到 Lesson 08 均采用按课独立提交，用 Git 历史即可随时对比任意两课之间的增量变化。

---

## 2. DX11 (`DirectX11-With-Windows-SDK`) → DX12 核心概念对照表

| DX11 中的老朋友 | DX12 中的新概念 | 一句话本质区别 |
| :--- | :--- | :--- |
| `ID3D11Device` | `ID3D12Device` | 都是资源工厂；DX12 把创建视图、队列、堆的职责全部显式暴露 |
| `ID3D11DeviceContext`（立即上下文） | `ID3D12CommandQueue` + `CommandAllocator` + `GraphicsCommandList` | DX12 **没有立即执行**！先录命令单（List），存进内存池（Allocator），再批量交给队列（Queue） |
| 驱动暗中同步 CPU/GPU | `ID3D12Fence` + Windows Event | 程序员自己发“路牌（Signal）”，在重置 Allocator 或覆盖 CB 前确认 GPU 跑完没 |
| 驱动暗中追踪资源读写状态 | `ID3D12Resource` + `ResourceBarrier` | 每次读写角色切换（如 `PRESENT <-> RENDER_TARGET`、`RT -> SRV`、`UAV -> SRV`）必须显式插屏障 |
| `InputLayout` + `VS` + `PS` + `RS` + `BS` + `DS` | `ID3D12PipelineState` (**PSO**) | 全部提前“焊死”成不可变对象；想切线框/关深度测试，就提前烘焙多个 PSO 直接切指针！ |
| 固定的 `b0/t0/s0` 寄存器绑定 | **RootSignature（根签名）** | 像函数签名一样提前声明 Shader 需要哪些参数（详见第 3 节四模式对比） |
| `ID3D11RenderTargetView*` 等独立对象 | **Descriptor Heap（描述符堆）** | 视图不再是独立 COM 对象，而是显存数组里的一个个槽位句柄（`CPU/GPU Handle`） |
| `D3D11_USAGE_IMMUTABLE` + `SubresourceData` | **Upload Heap → Default Heap** 手动拷贝 | 用 `Upload` 堆做 CPU→GPU 中转，再用 `CopyBufferRegion` / `CopyTextureRegion` 搬进显存 `Default` 堆 |
| `cbuffer` 16B 对齐 + `MAP_WRITE_DISCARD` | **256B 对齐** + 持久 `Map` + `FrameResources` | DX12 强制 CBV 大小和地址均为 256B 倍数；多帧并行时每帧各持一份 CB 防止互相覆盖 |
| `DirectXMath` (`LookAtLH` / `PerspectiveFovLH`) | 完全相同！ | 矩阵手系与 HLSL 列主序转置规则和 X_Jun DX11 课程 100% 一致 |

---

## 3. RootSignature 4 种参数绑定方式全景对比（本工程已全部集齐！）

RootSignature 总体积上限为 **64 DWORD**（每个 `RootConstants` 元素占 1 DWORD，`Root CBV/SRV/UAV` 占 2 DWORD，`DescriptorTable` 只占 1 DWORD）。

| 绑定方式 | 占用开销 | 需要 DescriptorHeap？ | 适用场景 | 本工程示例课程 |
| :--- | :--- | :--- | :--- | :--- |
| **Root Constants** | 1 DWORD / 32位值 | 否 | 高频更新的极小参数（色调、缩放、滤镜号） | [Lesson 03](Lessons/Lesson03_Texture.cpp)、[Lesson 06](Lessons/Lesson06_PostProcessRTT.cpp)、[Lesson 07](Lessons/Lesson07_ComputeShader.cpp) |
| **Root CBV** (`b0/b1`) | 2 DWORD | 否 | 常规 `cbuffer`，可直接用 `GPUVirtualAddress + offset` 偏移 | [Lesson 04](Lessons/Lesson04_3DCube.cpp)、[Lesson 05](Lessons/Lesson05_LightingMultiFrame.cpp)、[Lesson 08](Lessons/Lesson08_InstancingCamera.cpp) |
| **Root SRV** (`t0` Buffer) | 2 DWORD | 否 | **线性 Buffer** 类（如 `StructuredBuffer<InstanceData>`） | [Lesson 08](Lessons/Lesson08_InstancingCamera.cpp) |
| **Descriptor Table** | 1 DWORD / 整张表 | **是**（且须 `SHADER_VISIBLE`） | **Texture2D / RWTexture2D / 纹理数组** 等多维资源，或大批视图 | [Lesson 03](Lessons/Lesson03_Texture.cpp)、[Lesson 06](Lessons/Lesson06_PostProcessRTT.cpp)、[Lesson 07](Lessons/Lesson07_ComputeShader.cpp) |

> **关键记忆点**：`Texture2D` 和 `RWTexture2D` **不能**直接用 Root SRV/UAV 绑定，必须放进 `SHADER_VISIBLE` 的 `CBV_SRV_UAV` 描述符堆，通过 DescriptorTable 引用。

---

## 4. 同步模式对比：`ExecuteCommandListAndWait()` vs `FrameResources`

| 维度 | 简化同步通道（Lesson 01~04, 06~08） | 真正异步多帧（Lesson 05） |
| :--- | :--- | :--- |
| 核心流程 | `Reset` → 录命令 → `Execute` → **立刻 `SignalAndWait()`** → `Present` | 取当前 `backBufferIdx` 槽位 → **仅当该槽位未完成时等待** → 录命令 → `Execute` → `Present` → `Signal()` |
| CPU/GPU 并行度 | 串行（GPU 干活时 CPU 发呆） | **真并行**（GPU 画第 N 帧时，CPU 已在录制第 N+1 帧） |
| Allocator & CB 数量 | 共享 1 份 | **每帧独立 1 份**（`kFrameCount = 2`） |
| 适合目的 | 隔离同步干扰，专心吃透管线/纹理/RTT/Compute/实例化 | **真实游戏/引擎主循环标准写法** |

---

## 5. 8 大课程阅读导览与交互小实验

1. **透明底座 `Core/`**
   * [WinInclude.h](Core/WinInclude.h) — 公共头与 `WRL::ComPtr` 的 `&ptr` 释放陷阱说明。
   * [DXHelper.h](Core/DXHelper.h) — `AlignUp`、`SetDebugName`（对象命名）、`DX_CHECK_RET`、`ResolveProjectPath`。
   * [DXContext.cpp](Core/DXContext.cpp) — 独显枚举、Debug 调试器下自动开启 `ID3D12InfoQueue` 报错断点。
   * [DXWindow.cpp](Core/DXWindow.cpp) — Per-Monitor DPI V2、真实客户区校验、Flip 交换链、键鼠状态管理。
2. **[Lesson 01：清屏与命令录制](Lessons/Lesson01_ClearScreen.cpp)**
   * *实验*：注释掉“切回 `PRESENT`”屏障，按 `F5` 看 `ID3D12InfoQueue` 如何直接断在出错行！
3. **[Lesson 02：彩色三角形](Lessons/Lesson02_Triangle.cpp)** + [Triangle.hlsl](Shaders/02_Triangle/Triangle.hlsl)
   * *交互*：按 **`T`** 在两个预烘焙的 PSO（实体 / 线框）间零开销切换；修改 HLSL 后按 **`R`** 热重载。
4. **[Lesson 03：纹理贴图（修正版 `D3D12Ez`）](Lessons/Lesson03_Texture.cpp)** + [Texture.hlsl](Shaders/03_Texture/Texture.hlsl)
   * *要点*：区分 **`D3D12_TEXTURE_DATA_PITCH_ALIGNMENT`（256B 行对齐）** 与 **`D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`（512B 起始对齐）**。
   * *交互*：按 **`T`** 切换 `1x` / `3x` UV 平铺（复用 `RootConstants` 演示 `WRAP` 静态采样器）。
5. **[Lesson 04：3D 旋转立方体](Lessons/Lesson04_3DCube.cpp)** + [Cube3D.hlsl](Shaders/04_3DCube/Cube3D.hlsl)
   * *交互*：按 **`T`** 开关深度测试（立刻体验无 DSV 时的 3D 面穿模！），按 **`F`** 切换线框。
6. **[Lesson 05：双帧异步并行 + Blinn-Phong 光照](Lessons/Lesson05_LightingMultiFrame.cpp)** + [BlinnPhong.hlsl](Shaders/05_Lighting/BlinnPhong.hlsl)
   * *要点*：通过 `UsesCustomFrameLoop()` 接管主循环，实现 2 槽位 `FrameResources` 真异步并行 + `Root CBV (b1)` 地址偏移绘制 6 个物体。
   * *交互*：按 **`T`** 开关镜面高光，按 **`F`** 切换方向光旋转/固定。
7. **[Lesson 06：离屏渲染（RTT）与全屏后处理](Lessons/Lesson06_PostProcessRTT.cpp)** + [PostProcess.hlsl](Shaders/06_PostProcess/PostProcess.hlsl)
   * *要点*：双 Pass 渲染、`m_offscreenTex` 在 `RENDER_TARGET <-> PIXEL_SHADER_RESOURCE` 间显式转换、无 VertexBuffer 全屏三角形（`SV_VertexID`）。
   * *交互*：按 **`F`** 循环切换 5 种滤镜（原画 / 暖色暗角 / 灰度 / 反相 / Sobel 青色边缘检测）。
8. **[Lesson 07：Compute Shader 动态纹理](Lessons/Lesson07_ComputeShader.cpp)** + [ComputePattern.hlsl](Shaders/07_Compute/ComputePattern.hlsl)
   * *要点*：`Compute PSO`、`[numthreads(16,16,1)]` + `Dispatch(32,32,1)`、`UAV` 与 `SRV` 共堆排布、`UAV -> PIXEL_SHADER_RESOURCE` 跨管线同步。
   * *交互*：按 **`F`** 切换 3 种 GPU 并行算法（等离子干涉波 / 动态 Julia 分形 / 霓虹扫描雷达）。
9. **[Lesson 08：硬件实例化 + 自由漫游相机](Lessons/Lesson08_InstancingCamera.cpp)** + [InstancedCubes.hlsl](Shaders/08_Instancing/InstancedCubes.hlsl)
   * *要点*：仅用 **1 次 `DrawIndexedInstanced(36, 400, 0, 0, 0)`** + `Root SRV (StructuredBuffer)` 绘制 400 个独立运动立方体。
   * *交互*：按住**鼠标右键拖动**旋转视角，**`WASD`/`EQ`** 自由移动，**`Shift`** 加速，**`C`** 重置相机，**`F`** 切换行星环星系 / 正弦波浪阵列。

---

## 6. 本工程已修正的 `D3D12Ez-master` 6 个隐藏坑点

1. **每帧强行同步阻塞** → Lesson 05 已示范标准双帧 `FrameResources` 真异步并行。
2. **纹理 `RowPitch` 未按 256B 对齐** → Lesson 03 改用 `GetCopyableFootprints()` 并逐行拷贝。
3. **视口深度写反（`MinDepth=1, MaxDepth=0`）** → `DXWindow::GetViewport()` 已修正为 `0.0f ~ 1.0f`。
4. **Upload Heap 初始状态与 `Map` 读区间不规范** → 统一使用 `GENERIC_READ` + `D3D12_RANGE{0, 0}`。
5. **WIC 缺少 `CoInitializeEx` 且仅支持 2 种格式** → `ImageLoader` 已补齐线程级初始化、统一转 `RGBA8` 并内置棋盘格兜底。
6. **原项目 `Shutdown()` 释放顺序写反 & `Preset()` 拼写错误** → 现已严格按创建逆序释放并修正命名。

---

## 7. Debug Layer 高频报错速查表

| 报错关键词 | 常见原因 | 解决方案 |
| :--- | :--- | :--- |
| `BEFORE state does not match` | `ResourceBarrier` 的 `StateBefore` 与资源上一状态不一致 | 核对该资源初始状态及上一次屏障的 `StateAfter` |
| `RESOURCE_STATE_PRESENT` | `Present()` 时后备缓冲仍处于 `RENDER_TARGET` | 绘制结尾补上 `RENDER_TARGET -> PRESENT` 屏障 |
| `SetDescriptorHeaps` 崩溃/无效 | 对 `WRL::ComPtr` 误用 `&m_srvHeap`（先释放了对象！） | 改成 `ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };` |
| `CBV` 对齐报错 | 常量缓冲大小或 GPU 偏移不是 256B 的整数倍 | 使用 `struct alignas(256)` 或 `DXHelper::AlignUp(size, 256)` |
| `Live objects` 退出泄漏 | 释放顺序错误，或 `ResizeBuffers` 前未释放 BackBuffer | 先 `FlushGPU()` 再按创建逆序 `Reset()`；用 `SetDebugName` 快速定位泄漏对象名 |
| 高分屏画面发虚或比例异常 | 未开启 DPI 感知或未用 `GetClientRect` 校验实际像素尺寸 | `DXWindow::Init()` 已开启 Per-Monitor DPI V2 并自动读取真实客户区尺寸 |
