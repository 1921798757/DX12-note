# D3D12 场景化实战学习手册（保姆级实操版）

> 本手册专为已有 **X_Jun `DirectX11-With-Windows-SDK`** 基础、希望通过**直接阅读可运行源码 + 动手破坏实验 + RenderDoc 抓帧验证**快速吃透 **DirectX 12** 的学习者编写。  
> 全部 **8 大应用场景** 已完成并通过 `Debug|x64` / `Release|x64` 双配置零警告编译。
>
> 想看学完 DX12 之后的 **两年期 CG × GPU Compute / AI Infra 双轨路线与 GitHub 建库规划**？请阅读 **[ROADMAP.md](ROADMAP.md)**。

---

## 0. 零负担起步与 `Core/` 最小阅读清单（约 45 分钟）

千万不要一开始就从头到尾啃完 `Core/`！`DXWindow.cpp` 里大半是 Win32 窗口、DPI、输入处理等非 DX12 样板代码。严格按下面两步走：

### Step 0.1：先玩一遍 + 建立地图感（15 分钟）
1. 用 Visual Studio 2022 打开 [D3D12.sln](D3D12.sln)，配置选 **`Debug | x64`**，按 `F5` 运行。
2. 依次按下 **`1`~`8`** 切遍全部 8 个场景，并在每个场景按 **`T` / `F` / `Space` / `R`**（Lesson 08 再试试右键拖动 + `WASD/EQ`），先建立画面直觉。
3. 快速扫读本文 **第 2、3、4 节** 的三张对照表（**不死背**，当成随时查的字典）。

### Step 0.2：`Core/` 只读这 3 处，其余先全部当黑盒（30 分钟）

| 优先级 | 文件与精确位置 | 只看什么 |
| :--- | :--- | :--- |
| **必读 ①** | [Core/DXContext.cpp](Core/DXContext.cpp)（全文 198 行） | `Init()`（L7-L117）：记清 `Device`、`CommandQueue`、`Fence+Event`、`CommandAllocator`、`GraphicsCommandList` 5 个对象的分工。<br>`BeginCommandList()`（L140-L152）、`ExecuteCommandListAndWait()`（L154-L166）、`SignalAndWait()`（L168-L198）：看懂“录命令 → 提交 → 等 Fence”的闭环。 |
| **必读 ②** | [Core/DXWindow.cpp](Core/DXWindow.cpp)（**只看两段**） | SwapChain 与 RTV 描述符堆创建（L99-L151，注意 DX12 传的是 `CommandQueue` 而非 `Device`）。<br>`CreateBackBufferRTVs()`（L349-L362）：如何把两张 BackBuffer 写入 RTV 堆。<br>*跳过：窗口注册、消息循环、全屏、输入逻辑。* |
| **必读 ③** | [main.cpp](main.cpp) | 主循环渲染分发（L219-L237）：看清简化同步通道 vs Lesson 05 `UsesCustomFrameLoop()`。<br>退出逆序清理（L260-L272）：先 `FlushGPU()` 再逐层释放。 |

> **暂时跳过的底座文件**：[Core/DXHelper.h](Core/DXHelper.h)、[Core/ShaderHelper.cpp](Core/ShaderHelper.cpp)、[Core/ImageLoader.cpp](Core/ImageLoader.cpp)、[Core/DXDebugLayer.cpp](Core/DXDebugLayer.cpp)。遇到它们时在 VS 里按 **`F12`** 跳进去瞄一眼即可。

---

## 1. 快速上手与快捷键

### 全局快捷键
| 按键 | 功能 |
| :--- | :--- |
| `1` ~ `8` | 实时切换 8 大场景（内部自动 `FlushGPU()` 并安全释放旧场景资源） |
| `R` | **热重载当前场景**（改完 `.hlsl` 着色器不用重新编译 C++，按 `R` 立刻生效！） |
| `Space` | 暂停 / 恢复当前场景动画 |
| `T` / `F` | 场景专属教学对比开关（状态实时显示在窗口标题栏） |
| `F11` | 切换无边框全屏 |
| `ESC` | 退出程序（Debug 下退出时自动调用 `ReportLiveObjects` 检查 COM 泄漏） |

### 断点单步 & Git 里程碑习惯
* **启动直达某一课**：修改 [main.cpp](main.cpp#L35) 的 `constexpr int kDefaultLesson = 1;`（改为 `1`~`8`）。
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

## 5. 8 大课程逐课保姆级实操手册

> **每课通用 6 步流程**：  
> ① 改 [main.cpp](main.cpp#L35) 的 `kDefaultLesson` 为当前课号 → ② 精读下表指定的函数/行号 → ③ 打断点单步看变量变化 → ④ **亲手做一遍破坏/改代码实验** → ⑤ 按建议时机用 **RenderDoc** 抓帧验证 → ⑥ 对照“通关自检”打勾（全过再下一课）。

---

### Lesson 01：清屏与命令录制（[Lesson01_ClearScreen.cpp](Lessons/Lesson01_ClearScreen.cpp)）
* **读什么**：`Render()`（L33-L58），只有 3 步：`PRESENT -> RENDER_TARGET` 屏障 → `ClearRenderTargetView` → `RENDER_TARGET -> PRESENT` 屏障。
* **断点观察**：在 L35 打断点连按 4 次 `F5`，观察 `backBuffer` 指针与 `DXWindow::Get().GetCurrentBackBufferIndex()` 在 `0` 和 `1` 之间交替变化。
* **动手实验**：
  1. 注释掉 L52-L57 的 `RENDER_TARGET -> PRESENT` 屏障，按 `F5` 运行——亲眼看 Debug 调试器下 `ID3D12InfoQueue` 如何直接断在出错行！看完再恢复。
  2. 把 `Update()` 里的 `m_clearColor` 改成固定颜色或更快的呼吸频率，感受命令录制与每帧更新的分离。
* **RenderDoc**：本课跳过（只有 Clear，信息太少）。
* **通关自检**：
  - [ ] 能口述为什么后备缓冲每帧必须成对插入 `PRESENT <-> RENDER_TARGET` 屏障。
  - [ ] 知道为什么不能跳过 `BeginCommandList()` 直接调 `ClearRenderTargetView`。

---

### Lesson 02：最小渲染管线（[Lesson02_Triangle.cpp](Lessons/Lesson02_Triangle.cpp) + [Triangle.hlsl](Shaders/02_Triangle/Triangle.hlsl)）
* **读什么**：
  * `CreatePipeline()`（L50-L160）：最小 `RootSignature`、HLSL 运行时编译、`InputLayout`、双 `PSO`（实体 / 线框）。
  * `CreateVertexBuffer()`（L162-L234）：`DEFAULT` 堆 + 临时 `UPLOAD` 堆 + `CopyBufferRegion` + `COPY_DEST -> VERTEX_AND_CONSTANT_BUFFER` 屏障。
  * `Render()`（L236-L278）：绑定 PSO、RootSignature、Viewport、ScissorRect 并 `DrawInstanced(3, 1, 0, 0)`。
* **断点观察**：在 `CreateVertexBuffer()` 的 `ExecuteCommandListAndWait()` 前后观察 `uploadBuffer` 何时析构，以及 `m_vbView` 为什么只需要 GPU 虚拟地址、不需要描述符堆。
* **动手实验**：
  1. 运行中直接修改 [Triangle.hlsl](Shaders/02_Triangle/Triangle.hlsl) 的输出颜色，回窗口按 **`R`** 热重载立刻看效果。
  2. 注释掉 `Render()` 中的 `RSSetScissorRects` 调用，运行看画面是不是直接变黑（加深“裁剪矩形必设”的记忆）。
  3. 把 3 个顶点扩成 6 个顶点（两个三角形），画出一个彩色正方形。
* **RenderDoc**：可选初体验（看看 Triangle 的 VS/PS 绑定）。
* **通关自检**：
  - [ ] 理解为什么 PSO 一旦创建不可修改，切线框需要预烘焙第二个 PSO。
  - [ ] 清楚为什么临时 `uploadBuffer` 必须等 `ExecuteCommandListAndWait()` 返回后才能安全析构。

---

### Lesson 03：纹理贴图与根常量（[Lesson03_Texture.cpp](Lessons/Lesson03_Texture.cpp) + [Texture.hlsl](Shaders/03_Texture/Texture.hlsl)）
* **读什么**：
  * `CreatePipeline()`（L71-L216）：3 个 RootParameter（2 组 `RootConstants` + 1 张 `DescriptorTable`）与 `StaticSampler`。
  * `CreateResourcesAndUpload()`（L218-L396）：重点精读 **`GetCopyableFootprints`**（L297）、逐行拷贝（L322）、`CopyTextureRegion`（L354）、`SHADER_VISIBLE` 描述符堆（L376-L389）。
  * `Render()`（L398-L463）：重点看 L417-L420 的 `ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };` 避坑注释。
* **断点观察**：
  * 在 L322 观察 `texFootprint.Footprint.RowPitch` 与 `image.SourceRowPitch()`（可以临时换一张宽度**不是 64 倍数**的 PNG，如 `300x300`，亲眼看到 `RowPitch` 会被硬件向上对齐到 `256` 的倍数！）。
* **动手实验**：
  1. 把 `staticSampler.AddressU/V` 从 `WRAP` 改成 `CLAMP` 或 `BORDER`，运行后按 **`T`** 切 3x UV 平铺，直观对比寻址模式。
  2. 故意去掉 `m_texture` 的 `COPY_DEST -> PIXEL_SHADER_RESOURCE` 屏障，观察 Debug Layer 的 `BEFORE state` 报错。
* **RenderDoc**：可选（点开 PS 阶段的 `t0` 查看纹理与 `s0` 静态采样器）。
* **通关自检**：
  - [ ] 分清 `D3D12_TEXTURE_DATA_PITCH_ALIGNMENT`（**256B** 行对齐）与 `D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT`（**512B** 起始对齐）。
  - [ ] 知道为什么 `Texture2D` 必须放在 `SHADER_VISIBLE` 堆中通过 `DescriptorTable` 绑定。
  - [ ] 牢记为什么不能对 `ComPtr<ID3D12DescriptorHeap>` 直接取地址 `&m_srvHeap`。

---

### Lesson 04：3D 旋转立方体（[Lesson04_3DCube.cpp](Lessons/Lesson04_3DCube.cpp) + [Cube3D.hlsl](Shaders/04_3DCube/Cube3D.hlsl)）
* **读什么**：
  * `Update()`（L80-L117）：左手系 `LookAtLH` / `PerspectiveFovLH` + `XMMatrixTranspose`。
  * `CreatePipeline()`（L119-L229）：预烘焙 3 个 PSO（深度开 / 深度关 / 线框）。
  * `CreateCubeGeometry()`（L231-L333）：用**单个 Upload Buffer** 同时搬运 VB 与 IB。
  * `CreateConstantBuffer()`（L335-L357）：256B 对齐与持久 `Map`（`D3D12_RANGE{0, 0}`）。
  * `CreateDepthBuffer()`（L359-L402）与 `Render()`（L404-L448）。
* **断点观察**：在 VS 监视窗口确认 `sizeof(ObjectConstants) == 256`；拖动窗口大小触发 `OnResize()`，观察深度缓冲被安全重建。
* **动手实验**：
  1. 运行时按 **`T`** 关掉深度测试，观察背面/远面覆盖近面的 3D 穿模效果；按 **`F`** 观察线框拓扑。
  2. **阶段 A 综合小考（强烈推荐亲手做一次）**：试着把 **Lesson 03 的纹理贴到 Lesson 04 的 3D 立方体 6 个面上**（同时用上 `Root CBV + DescriptorTable + StaticSampler + DSV`）。能独立缝合跑通，说明 DX12 基础管线彻底入门！
* **RenderDoc 第 1 次必抓帧**：
  1. 启动 `build/x64-Debug/bin/D3D12.exe` 并按 `F12` 截帧。
  2. 在 `Event Browser` 点中 `DrawIndexedInstanced(36)` → 打开 `Pipeline State`。
  3. 看 **IA / Mesh Viewer**：对比 `VS Input`（局部空间立方体）与 `VS Output`（裁剪空间透视变形后的立方体）。
  4. 看 **VS**：展开 `b0` 查看上传的 MVP 矩阵数值。
  5. 看 **OM**：点开 `Lesson04_DepthBuffer` 查看黑白深度缓冲图（越近越暗）。
* **通关自检**：
  - [ ] 能解释为什么 `Root CBV` 不需要 DescriptorHeap，而 `DescriptorTable` 需要。
  - [ ] 知道为什么常量缓冲必须 256B 对齐，以及持久 `Map` 相比 DX11 `MAP_WRITE_DISCARD` 的优势。

---

### Lesson 05：双帧异步并行 + 光照（[Lesson05_LightingMultiFrame.cpp](Lessons/Lesson05_LightingMultiFrame.cpp) + [BlinnPhong.hlsl](Shaders/05_Lighting/BlinnPhong.hlsl)）
* **读什么**（**全工程含金量最高的一课**）：
  * `CreateFrameResources()`（L443-L494）：理解为什么每帧各持 1 份 `CommandAllocator`、`PassCB`、`ObjectCB`。
  * `RenderCustomFrame()`（L125-L275）：重点精读第 2 步 `WaitForFenceValue(frame.fenceValue)`（L134，**帧首按槽位等待，而非帧尾全等待**）以及 L248-L254 用 `GPUVirtualAddress` 偏移切换 6 个物体的 `b1`。
  * `WaitForFenceValue()` / `WaitForAllFrames()`（L529-L563）。
* **断点观察**：在 L134 打断点连续走 3 帧，记录每帧的 `backBufferIdx`、`frame.fenceValue`、`m_fence->GetCompletedValue()`，亲眼验证异步帧环怎么轮转。
* **动手实验**：
  1. 把 `kObjectCount` 从 `6` 改成 `10`，多加 4 个不同高度/颜色/光泽度的卫星立方体。
  2. 思考题：如果把 `m_frames[i].objectCB` 合并成全程序共享 1 份（且关闭 VSync），GPU 还在画第 N 帧时 CPU 改写它会出现什么问题？
* **RenderDoc**：在 `Event Browser` 展开 6 次 `DrawIndexedInstanced(36)`，点击相邻两次 Draw，确认 `b1` 的 GPU 地址偏移恰好差 **256 字节**。
* **通关自检**：
  - [ ] 能画一张时间轴草图，讲清“CPU 录第 N+1 帧时 GPU 正在画第 N 帧”的 `Allocator / CB / Fence` 生命周期。
  - [ ] 知道为什么 `worldInvTranspose`（逆转置矩阵）能修正扁平地板等非均匀缩放物体的法线。

---

### Lesson 06：离屏渲染（RTT）与全屏后处理（[Lesson06_PostProcessRTT.cpp](Lessons/Lesson06_PostProcessRTT.cpp) + [PostProcess.hlsl](Shaders/06_PostProcess/PostProcess.hlsl)）
* **读什么**：
  * `CreateOffscreenTargets()`（L477-L542）：看同一张 `m_offscreenTex` 怎么同时建 `RTV` 和 `SRV`，以及**为何初始状态要设为 `PIXEL_SHADER_RESOURCE`**。
  * `Render()`（L138-L227）：Pass 1 画 3D 场景 → 一次 `ResourceBarrier(2, pass2Barriers)` 批量切换两个资源 → Pass 2 无 `VertexBuffer` 画全屏三角形（`SV_VertexID`）。
* **断点观察**：拖动窗口缩放，观察 `OnResize()` 同步重建 `m_offscreenTex` 与 `m_depthBuffer`；打开 [PostProcess.hlsl](Shaders/06_PostProcess/PostProcess.hlsl) 看懂 `SV_VertexID` 如何算出覆盖屏幕的 3 个顶点。
* **动手实验**：在 [PostProcess.hlsl](Shaders/06_PostProcess/PostProcess.hlsl) 里新增第 6 种滤镜（例如 RGB 色差或像素马赛克），同步更新 `kFilterCount`（或直接替换某一个 `case` 按 **`R`** 热重载）。
* **RenderDoc 第 2 次必抓帧（收获最大！）**：
  1. 截帧后，先在 `Event Browser` 选中 **Pass 1 最后一次 Draw** → 打开 `Texture Viewer` 看 `Lesson06_OffscreenRT`（未加滤镜的原始 3D 场景）。
  2. 再往下点到 **Pass 2 的 `DrawInstanced(3)`** → 查看 `Pipeline State` 的 **PS**：确认输入 `t0` 正是刚才的 `Lesson06_OffscreenRT`，输出目标变成了 `DXWindow_BackBuffer_X`，画面变成了当前滤镜成图。
* **通关自检**：
  - [ ] 能解释为什么把 `m_offscreenTex` 初始状态设为 `PIXEL_SHADER_RESOURCE` 可以避免第一帧 `BEFORE state` 报错。
  - [ ] 掌握合并提交多条 `ResourceBarrier` 以及无 VBV 全屏三角形的技巧。

---

### Lesson 07：Compute Shader 动态纹理（[Lesson07_ComputeShader.cpp](Lessons/Lesson07_ComputeShader.cpp) + [ComputePattern.hlsl](Shaders/07_Compute/ComputePattern.hlsl)）
* **读什么**：
  * `CreateComputePipeline()`（L143-L191）：极简的 `Compute PSO`。
  * `CreateTextureAndHeap()`（L265-L319）：`D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS`，以及 `[0]=UAV` 和 `[1]=SRV` 共用一个 `SHADER_VISIBLE` 描述符堆。
  * `Render()`（L57-L141）：`Dispatch(32, 32, 1)`（L93）与 `UAV -> PIXEL_SHADER_RESOURCE` 跨管线屏障。
* **断点观察**：在 `Render()` 中对比 `uavGpuHandle.ptr` 与 `srvGpuHandle.ptr`，确认相差恰好 `m_descriptorStep`；核对 HLSL `[numthreads(16, 16, 1)]` × `Dispatch(32, 32, 1)` = `512 × 512` 像素。
* **动手实验**：
  1. 把 [ComputePattern.hlsl](Shaders/07_Compute/ComputePattern.hlsl) 的 `[numthreads(16, 16, 1)]` 改成 `[numthreads(8, 8, 1)]`，并同步把 C++ 里的 `groupCount` 改成 `kTexSize / 8`，重新观察结果。
  2. 临时把 `Dispatch(groupCount / 2, groupCount / 2, 1)`，亲眼看到只有左上角 1/4 纹理被更新。
* **RenderDoc 第 3 次必抓帧**：
  1. 在 `Event Browser` 选中 `Dispatch(32, 32, 1)`。
  2. 打开 `Texture Viewer`，切换 `Lesson07_ComputeTexture` 在该 Dispatch **之前 vs 之后** 的画面变化。
  3. **必试功能**：在纹理上任意选一个像素右键执行 **Debug Thread / Compute Shader**，单步调试 GPU 并行代码！
* **通关自检**：
  - [ ] 理解 Compute 管线与 Graphics 管线的区别。
  - [ ] 深刻理解 `ThreadGroup` / `Dispatch` 概念（它直接对应未来 CUDA 的 `Block` / `Grid`，见 [ROADMAP.md](ROADMAP.md)）。

---

### Lesson 08：硬件实例化 + 自由漫游相机（[Lesson08_InstancingCamera.cpp](Lessons/Lesson08_InstancingCamera.cpp) + [InstancedCubes.hlsl](Shaders/08_Instancing/InstancedCubes.hlsl)）
* **读什么**：
  * `CreatePipeline()`（L257-L319）：重点看槽位 1 的 `D3D12_ROOT_PARAMETER_TYPE_SRV`（无需描述符堆直接绑 `StructuredBuffer`）。
  * `Update()`（L85-L216）：自由相机 Yaw/Pitch 计算与 400 个实例矩阵更新。
  * `Render()`（L218-L255）：**1 次 `DrawIndexedInstanced(36, kInstanceCount, 0, 0, 0)`**（L250）。
* **断点观察**：确认 `sizeof(InstanceData)` 是紧密排列（无需 256B 对齐，区别于 CBV）。
* **动手实验**：
  1. 把 `kInstanceCount` 改成 `1600`（并把波浪阵列的 `kGrid` 改成 `40`），体验 1 次 DrawCall 渲染 1600 个物体的流畅感。
  2. **进阶修复练习**：目前波浪队形用了非均匀缩放 `XMMatrixScaling(0.55f, height, 0.55f)`，但 Shader 用了 `(float3x3)inst.world` 变换法线。试着给 `InstanceData` 补上 `worldInvTranspose` 修正法线偏差。
  3. 思考题：如果要把 Lesson 08 搬进 Lesson 05 的双帧异步主循环，`m_instanceBuffer` 应该怎么改造？
* **RenderDoc 第 4 次抓帧**：
  1. 选中唯一的 `DrawIndexedInstanced(36, 400)`。
  2. 在 `Pipeline State` → **VS** 点开 `t0`（`StructuredBuffer`），查看 400 个实例的矩阵和颜色表格。
  3. 打开 `Mesh Viewer`，切换不同 `Instance ID` 查看对应立方体变换后的位置。
* **通关自检**：
  - [ ] 能完整对比 `Root Constants` / `Root CBV` / `Root SRV` / `DescriptorTable` 各自的硬件开销与适用资源类型。
  - [ ] 清楚 `m_instanceBuffer` 每帧写同一份内存为何只能在同步通道下安全运行、在异步多帧下必须按帧拆分。

---

## 6. RenderDoc 抓帧速成操作（针对本工程）

1. **一定要抓 `Debug | x64` 版本**：`build/x64-Debug/bin/D3D12.exe`。  
   *原因*：本工程在 `_DEBUG` 下自动启用了 `DXHelper::SetDebugName()`（资源名显示为 `Lesson06_OffscreenRT` 而不是 `0x0000023A...`）以及 `D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION`（支持在 RenderDoc 里单步调试 HLSL 源码）。
2. **Launch Application 配置**：
   * `Executable Path`：选择 `d:\AAA-Programing\D3D12\build\x64-Debug\bin\D3D12.exe`
   * `Working Directory`：填 `d:\AAA-Programing\D3D12`（其实工程有 `ResolveProjectPath` 自动向上查找，但填根目录最稳）
   * 点击 `Launch`，窗口启动后切到目标课程（如按 `4`、`6`、`7`、`8`），按 **`F12`**（或 `PrintScreen`）截取 1 帧。
3. **4 个最常用的面板**：
   * `Event Browser`：看这一帧按顺序提交了哪些 Draw / Dispatch / Clear。
   * `Pipeline State`：选中某条 Draw/Dispatch 后，检查 IA/VS/PS/CS/OM 绑定的所有缓冲区、纹理、采样器和 PSO 状态。
   * `Texture Viewer`：查看任意 RT / Depth / UAV 纹理在某条命令前后的像素内容与数值。
   * `Mesh Viewer`：查看顶点输入（VS In）与投影变换后（VS Out）的 3D 几何体。

---

## 7. 本工程已修正的 `D3D12Ez-master` 6 个隐藏坑点

1. **每帧强行同步阻塞** → Lesson 05 已示范标准双帧 `FrameResources` 真异步并行。
2. **纹理 `RowPitch` 未按 256B 对齐** → Lesson 03 改用 `GetCopyableFootprints()` 并逐行拷贝。
3. **视口深度写反（`MinDepth=1, MaxDepth=0`）** → `DXWindow::GetViewport()` 已修正为 `0.0f ~ 1.0f`。
4. **Upload Heap 初始状态与 `Map` 读区间不规范** → 统一使用 `GENERIC_READ` + `D3D12_RANGE{0, 0}`。
5. **WIC 缺少 `CoInitializeEx` 且仅支持 2 种格式** → `ImageLoader` 已补齐线程级初始化、统一转 `RGBA8` 并内置棋盘格兜底。
6. **原项目 `Shutdown()` 释放顺序写反 & `Preset()` 拼写错误** → 现已严格按创建逆序释放并修正命名。

---

## 8. Debug Layer 高频报错速查表

| 报错关键词 | 常见原因 | 解决方案 |
| :--- | :--- | :--- |
| `BEFORE state does not match` | `ResourceBarrier` 的 `StateBefore` 与资源上一状态不一致 | 核对该资源初始状态及上一次屏障的 `StateAfter` |
| `RESOURCE_STATE_PRESENT` | `Present()` 时后备缓冲仍处于 `RENDER_TARGET` | 绘制结尾补上 `RENDER_TARGET -> PRESENT` 屏障 |
| `SetDescriptorHeaps` 崩溃/无效 | 对 `WRL::ComPtr` 误用 `&m_srvHeap`（先释放了对象！） | 改成 `ID3D12DescriptorHeap* heaps[] = { m_srvHeap.Get() };` |
| `CBV` 对齐报错 | 常量缓冲大小或 GPU 偏移不是 256B 的整数倍 | 使用 `struct alignas(256)` 或 `DXHelper::AlignUp(size, 256)` |
| `Live objects` 退出泄漏 | 释放顺序错误，或 `ResizeBuffers` 前未释放 BackBuffer | 先 `FlushGPU()` 再按创建逆序 `Reset()`；用 `SetDebugName` 快速定位泄漏对象名 |
| 高分屏画面发虚或比例异常 | 未开启 DPI 感知或未用 `GetClientRect` 校验实际像素尺寸 | `DXWindow::Init()` 已开启 Per-Monitor DPI V2 并自动读取真实客户区尺寸 |
