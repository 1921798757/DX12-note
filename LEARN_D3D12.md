# D3D12 场景化实战学习手册

> 本手册专为已有 **X_Jun `DirectX11-With-Windows-SDK`** 基础、希望通过**直接阅读可运行源码**快速掌握 **DirectX 12** 的学习者编写。  
> 它同时也是本仓库的**“长期上下文锚点”**——即使将来开启新对话窗口继续扩展 Phase 2（Lesson 05~08），AI 或你本人只要先读本文件，就能立刻无缝衔接。

---

## 1. 快速上手与切换方式

用 Visual Studio 2022 打开 [D3D12.sln](D3D12.sln)，选择 **`Debug | x64`**，直接按 `F5` 运行。

### 运行时快捷键
| 按键 | 功能 |
| :--- | :--- |
| `1` ~ `4` | 实时切换不同场景（内部会先 `FlushGPU()` 再安全释放旧场景并初始化新场景） |
| `R` | **热重载当前场景**（改完 `.hlsl` 着色器不用重新编译 C++，按 `R` 立刻生效！） |
| `Space` | 暂停 / 恢复当前场景动画 |
| `F11` | 切换无边框全屏 |
| `ESC` | 退出程序（Debug 下会自动调用 `ReportLiveObjects` 检查 COM 泄漏） |

### 想用 Git 切回某一课 & 断点单步？
* **单步调试某一课**：改 [main.cpp](main.cpp) 顶部的 `constexpr int kDefaultLesson = 1;`（改为 `1`~`4`）即可启动直达。
* **Git 里程碑建议**：你平时喜欢每节课提交一次 Git。现在可以在完成 Phase 1 后提交一个 `milestone: phase1 (Core + Lesson 01-04)`，之后每学完或扩展一课打一个 tag（如 `lesson-05`），随时回溯对比。

---

## 2. DX11 (`DirectX11-With-Windows-SDK`) → DX12 核心概念对照表

| DX11 中的老朋友 | DX12 中的新概念 | 一句话本质区别 |
| :--- | :--- | :--- |
| `ID3D11Device` | `ID3D12Device` | 都是资源工厂；DX12 把创建视图、队列、堆的职责都显式暴露了 |
| `ID3D11DeviceContext`（立即上下文） | `ID3D12CommandQueue` + `CommandAllocator` + `GraphicsCommandList` | DX12 **没有立即执行**！必须先录命令单（List），存进内存池（Allocator），再打包交给队列（Queue） |
| 驱动暗中同步 CPU/GPU | `ID3D12Fence` + Windows Event | 程序员自己发“路牌（Signal）”，判断 GPU 跑完没，避免提前覆盖/释放显存 |
| 驱动暗中追踪资源读写状态 | `ID3D12Resource` + `ResourceBarrier` | 每次读写角色切换（如 `PRESENT <-> RENDER_TARGET`、`COPY_DEST -> SRV`）必须显式插屏障 |
| `InputLayout` + `VS` + `PS` + `RS` + `BS` + `DS` | `ID3D12PipelineState` (**PSO**) | 全部“焊死”成一个不可变对象，消除绘制时的驱动重编译卡顿 |
| 固定的 `b0/t0/s0` 寄存器绑定 | **RootSignature（根签名）** | 像函数签名一样提前声明 Shader 需要哪些参数（RootConstants / Root CBV / DescriptorTable / StaticSampler） |
| `ID3D11RenderTargetView*` 等独立视图对象 | **Descriptor Heap（描述符堆）** | 视图不再是独立的 COM 对象，而是显存数组里的一个个槽位句柄（`CPU/GPU Handle`） |
| `D3D11_USAGE_IMMUTABLE` + `SubresourceData` | **Upload Heap → Default Heap** 手动拷贝 | 用 `Upload` 堆做 CPU→GPU 中转，再用 `CopyBufferRegion` / `CopyTextureRegion` 搬进纯显存 `Default` 堆 |
| `cbuffer` 16 字节对齐 + `MAP_WRITE_DISCARD` | **256 字节对齐** + 持久 `Map`（+ 多帧缓冲） | DX12 硬件强制 CBV 地址和大小均为 256B 的倍数；推荐初始化 `Map` 一次，每帧直接 `memcpy` |
| `DirectXMath` (`LookAtLH` / `PerspectiveFovLH`) | 完全相同！ | 矩阵手系与 HLSL 列主序转置规则和 X_Jun DX11 课程 100% 一致 |

---

## 3. 两个常见新手困惑解答

### 3.1 `Microsoft::WRL::ComPtr` vs 手搓 `ComPointer`
* **结论**：本工程使用微软官方 `Microsoft::WRL::ComPtr`（与你的 X_Jun DX11 课程、微软官方样例、龙书完全一致）。
* **为什么视频里说“微软 ComPtr 有问题”？**  
  绝大多数吐槽其实都源自 **`ComPtr::operator&()` 的陷阱**：
  * `&ptr` 等价于 `ptr.ReleaseAndGetAddressOf()`——它会**先释放旧对象**，再返回指针地址！
  * **创建对象时**很好用：`device->CreateCommandQueue(&desc, IID_PPV_ARGS(&m_queue));`
  * **传输入数组时千万别用 `&`**：例如 `D3D12Ez` 原版写 `cmdList->SetDescriptorHeaps(1, &srvheap);`，用它自研的 `ComPointer` 碰巧没事；换成 `WRL::ComPtr` 这么写会**当场释放 `m_srvHeap` 并崩溃**！
  * **正确写法**：永远显式构造裸指针数组：
    ```cpp
    ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };
    cmdList->SetDescriptorHeaps(1, heaps);
    ```
  * 若只取内部指针地址而不释放，使用 `ptr.GetAddressOf()`。

### 3.2 运行时编译 `D3DCompileFromFile` vs VS 离线编译 `.cso`
| 对比维度 | 运行时 `D3DCompileFromFile`（本项目采用） | VS 离线 `<FxCompile>` 生成 `.cso` |
| :--- | :--- | :--- |
| 改完 HLSL 后的体验 | 不用重新编译 C++，按 **`R` 键秒热重载** | 每次都要重新走 VS 构建步骤 |
| 工程配置复杂度 | 极简，`.hlsl` 只需挂在 `<None>` 下 | 每加一个 Shader 都要改 `.vcxproj` XML |
| 支持的 Shader Model | 最高 SM `5.1`（FXC 编译器） | 用 `dxc.exe` 可支持 SM `6.0+` / Mesh Shader / 光追 |
| 适合阶段 | **入门学习、快速实验**（与 X_Jun DX11 一致） | 正式发布、或需要 SM 6.x 高级特性时 |

---

## 4. `D3D12Ez-master` 原版 6 个隐藏坑点与本工程修正记录

1. **每帧强行同步阻塞**：原版 `DXContext::ExecuteCommandList()` 每次提交都立刻 `SignalAndWait()`（Phase 1 为降低理解难度暂保留显式命名 `ExecuteCommandListAndWait()`，Phase 2 的 Lesson 05 将升级为真正的双帧并行 `FrameResources`）。
2. **纹理 `RowPitch` 未做 256 字节对齐**：原版写死 `width * 4`（只是碰巧示例图是 512 宽）。[Lesson03_Texture.cpp](Lessons/Lesson03_Texture.cpp) 已改用 `device->GetCopyableFootprints()` 计算真实行宽并逐行拷贝。
3. **视口深度写反**：原版写了 `MinDepth = 1.f; MaxDepth = 0.f;`。[DXWindow.cpp](Core/DXWindow.cpp) 已修正为标准 `0.0f` ~ `1.0f`。
4. **Upload Heap 状态与 `Map` 范围不规范**：原版用 `COMMON` 创建上传堆并传入非零读区间；本项目统一使用 `D3D12_RESOURCE_STATE_GENERIC_READ` + `D3D12_RANGE{0, 0}`。
5. **WIC 图片加载缺少 `CoInitializeEx`**：[ImageLoader.cpp](Core/ImageLoader.cpp) 已补齐线程级 COM 初始化、统一转换格式为 `RGBA8`，并提供棋盘格兜底。
6. **原项目 `DXContext::Shutdown()` 释放顺序写反**：原版先释放 `m_device` 再释放 `m_fence`；现已按创建逆序释放并修正 `Preset()` 拼写为 `Present()`。

---

## 5. Phase 1 阅读顺序与动手小实验（Core + Lesson 01~04）

建议按以下顺序读源码，每看完一课就顺手做一次小实验加深印象：

1. **透明底座（`Core/`）** — 快速浏览 [WinInclude.h](Core/WinInclude.h) → [DXHelper.h](Core/DXHelper.h) → [DXContext.h](Core/DXContext.h)/[DXContext.cpp](Core/DXContext.cpp) → [DXWindow.h](Core/DXWindow.h)/[DXWindow.cpp](Core/DXWindow.cpp)。
2. **[Lesson01_ClearScreen.cpp](Lessons/Lesson01_ClearScreen.cpp)** — 掌握录命令与 `PRESENT <-> RENDER_TARGET` 屏障。
   * *小实验*：注释掉“切回 `PRESENT`”屏障，在 Debug 下看 VS 输出窗口的报错。
3. **[Lesson02_Triangle.cpp](Lessons/Lesson02_Triangle.cpp)** + [Triangle.hlsl](Shaders/02_Triangle/Triangle.hlsl) — 掌握 `Upload -> Default`、最小 `RootSignature`、`PSO`。
   * *小实验*：把 `Triangle.hlsl` 的输出颜色改掉，**不要重编 C++**，直接按 `R` 键看热重载！
   * *小实验*：把 `psoDesc.RasterizerState.FillMode` 改成 `D3D12_FILL_MODE_WIREFRAME` 看看线框模式。
4. **[Lesson03_Texture.cpp](Lessons/Lesson03_Texture.cpp)** + [Texture.hlsl](Shaders/03_Texture/Texture.hlsl) — 完整修正版 `D3D12Ez`，掌握 `Texture2D`、`SHADER_VISIBLE` 描述符堆、`RootConstants`、`DescriptorTable`、`StaticSampler`。
   * *小实验*：把 `Assets/` 里的图片临时改名或换成任意宽度（如 300×200）的 PNG，观察棋盘格兜底和 `GetCopyableFootprints` 正常工作。
5. **[Lesson04_3DCube.cpp](Lessons/Lesson04_3DCube.cpp)** + [Cube3D.hlsl](Shaders/04_3DCube/Cube3D.hlsl) — 掌握 `IndexBuffer`、256B 对齐持久映射 `Root CBV`、深度缓冲 `DSV` 与 `OnResize()`。
   * *小实验*：把 `DepthEnable` 改成 `FALSE`，直观体验没有深度测试时立方体面“穿模”的现象。

---

## 6. Debug Layer 高频报错速查表

| 报错关键词 | 常见原因 | 解决方案 |
| :--- | :--- | :--- |
| `BEFORE state does not match` | `ResourceBarrier` 的 `StateBefore` 与资源实际上一状态不一致 | 核对该资源创建时的初始状态及上一次屏障的 `StateAfter` |
| `RESOURCE_STATE_PRESENT` | `Present()` 时后备缓冲仍停留在 `RENDER_TARGET` | 在绘制结尾补上 `RENDER_TARGET -> PRESENT` 屏障 |
| `SetDescriptorHeaps` 崩或无效 | 对 `WRL::ComPtr` 误用 `&m_srvHeap` | 改成 `ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };` |
| `CBV` 对齐报错 | 常量缓冲大小或偏移不是 256 字节的倍数 | 使用 `struct alignas(256)` 或 `DXHelper::AlignUp(size, 256)` |
| `Live objects` 退出泄漏 | 资源释放顺序错误，或 `ResizeBuffers` 前未释放 `BackBuffer` | 释放前先 `FlushGPU()`，再按创建逆序 `Reset()` |
| 窗口缩放后 `DXGI` 报错 | `OnResize` 时深度缓冲或 BackBuffer 仍被引用 | 先 `FlushGPU()` → `ReleaseBackBufferRTVs()` → `ResizeBuffers()` → 重建 RTV/DSV |

---

## 7. Phase 2 续接蓝图（Lesson 05 ~ 08，供后续新会话无缝接力）

当你体验完 Phase 1 并准备继续时，在新对话中只需说：**“请读取 `LEARN_D3D12.md`，按第 7 节蓝图继续实现 Phase 2（Lesson 05~08）。”**

### 约定不变的基础契约
* 沿用 `Core/` 现有接口与 `ILesson` 接口（`Init / Shutdown / OnResize / Update / Render / OnTogglePause / GetTitle / GetSummary`）。
* 全部文件 UTF-8（`.vcxproj` 已开启 `/utf-8`），使用 `Microsoft::WRL::ComPtr`，Shader 运行时编译（SM `5_1`），快捷键扩展到 `1`~`8`。
* 如需异步多帧渲染（Lesson 05+），**不要破坏** Lesson 01~04 的简单同步调用路径；可在 `DXContext` 上增加 `GetCommandQueue()` 外的辅助方法，或直接把 `FrameResource`（每帧独立 `CommandAllocator` + `FenceValue` + Upload CB）自包含地写在 Lesson 05~08 内（推荐，更能体现原汁原味 DX12 异步架构！）。

### 规划中的 4 个进阶场景
1. **`Lesson05_LightingMultiFrame`**（`Shaders/05_Lighting/BlinnPhong.hlsl`）：
   * 场景：多物体（地面 + 旋转立方体/球体）+ 方向光 Blinn-Phong 光照。
   * 核心知识：取消每帧阻塞的 `SignalAndWait`，自建双/三帧 `FrameResources`（每帧独立 `CommandAllocator`、按帧 `FenceValue` 等待、动态偏移的多物体 CBV）；可选给 `ILesson` 增加 `UsesCustomSubmit()` 或把 `Begin/End/Present` 的异步提交接口显式演示。
2. **`Lesson06_PostProcessRTT`**（`Shaders/06_PostProcess/`）：
   * 场景：离屏渲染一个 3D 场景到 `R8G8B8A8_UNORM` 纹理，再用全屏三角形做后处理（按键切换原图 / 灰度 / 反相 / Sobel 边缘检测）。
   * 核心知识：同一张纹理兼任 `RTV` 与 `SRV`，深度体验 `RENDER_TARGET <-> PIXEL_SHADER_RESOURCE` 屏障与双 Pass 管线。
3. **`Lesson07_ComputeShader`**（`Shaders/07_Compute/`）：
   * 场景：用 Compute Shader 在 GPU 上实时计算动态波纹/分形纹理并显示到屏幕。
   * 核心知识：`Compute PSO`、`Compute RootSignature`、`UAV`（无序访问视图）、`Dispatch()`、`UAV -> PIXEL_SHADER_RESOURCE` 屏障。
4. **`Lesson08_InstancingCamera`**（`Shaders/08_Instancing/`）：
   * 场景：数百个 3D 立方体阵列 + `WASD` / 鼠标右键拖拽自由漫游相机。
   * 核心知识：`StructuredBuffer<InstanceData>`（SRV）、`DrawIndexedInstanced` 单次 DrawCall 批量绘制、可复用交互相机类。
