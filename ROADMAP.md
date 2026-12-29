# 两年期 CG × GPU Compute / AI Infra 双轨成长与求职路线图

> 适用阶段：**距离正式找工作还有约 2 年**、目前正在夯实 **C++ + DirectX 12** 基础。  
> 核心思路：**用 DX12 建立最扎实的 GPU 硬件心智模型，再平滑打通 CUDA / 系统 C++ / 高性能计算，最终走“可进可退的双通道”求职策略。**

---

## 1. 核心判断：AI Infra 适不适合你的技术栈？

**非常适合，而且是你目前 ROI（投入产出比）最高的跨界方向之一。**

很多初学者容易把“图形学（CG）”和“AI Infra / GPU 计算”看成两个毫无关系的领域，实际上**一旦跨过“画三角形”阶段，它们底层操作的是同一颗 GPU、同一套显存层次和调度哲学**：

| DX12 / 现代图形概念 | CUDA / AI Infra 等价概念 | 共同的 GPU 硬件本质 |
| :--- | :--- | :--- |
| `Compute Shader` + `[numthreads]` + `Dispatch` | `CUDA Kernel` + `Block` + `Grid` | 大规模 SIMT 并行线程调度 |
| `Wave`（SM 6.0 Wave Intrinsics） | `Warp`（32 线程锁步执行） | 硬件最小执行单元、分支发散与归约 |
| `groupshared` 共享内存 | `__shared__` Shared Memory | 片上高速 SRAM、Bank Conflict 规避 |
| `CommandQueue` + `Fence` + `Event` | `CUDA Stream` + `Event` | CPU/GPU 异步流水线重叠（Overlap） |
| `Upload / Default / Readback` 堆 | `Pinned Host / Device / D2H` 内存 | PCIe 带宽瓶颈、显存对齐与合并访存 |
| `ResourceBarrier` / `UAV Barrier` | Stream 同步 / `__syncthreads()` | 内存可见性与读写依赖（RAW/WAR/WAW） |
| `PIX` / `RenderDoc` / `Nsight Graphics` | `Nsight Systems` / `Nsight Compute` | Roofline 瓶颈分析、Occupancy 与带宽调优 |

### 为什么要走“双通道”，而不是赌单边？
两年后秋招时，这套技术栈可以同时覆盖**三类高壁垒岗位**，不会把自己绑死在缩 HC 的初级游戏岗上：
1. **AI Infra / 推理加速 / GPU 算子优化**（HC 盘子大、薪资高）：CUDA / Triton / TensorRT / 端侧推理引擎。
2. **CG × AI 黄金交叉岗**（最稀缺、竞争最小）：3D Gaussian Splatting (3DGS) 实时化、具身智能/自动驾驶高速渲染仿真、神经渲染管线。
3. **硬核实时渲染 / 芯片厂图形优化**（传统赛道里的头部高薪）：UE5 渲染管线、驱动优化、跨平台渲染器架构。

---

## 2. 两年 4 阶段详细时间表

### Phase 1（第 1 ~ 3 个月）：吃透现代图形 API 与 GPU 心智模型
* **主线任务**：
  1. 按 **[LEARN_D3D12.md](LEARN_D3D12.md)** 完成当前工程 Lesson 01 ~ 08，**必做 Lesson 04 / 06 / 07 / 08 四次 RenderDoc 抓帧**。
  2. 完成“阶段 A 小考”：把 Lesson 03 纹理贴到 Lesson 04 的 3D 立方体上。
* **进阶加餐（吃透 8 课后，从下面选 2 项自己动手加进去）**：
  * **Shadow Mapping**：学 `R32_TYPELESS` 深度图转 SRV、`DEPTH_WRITE <-> PIXEL_SHADER_RESOURCE`、PCF 比较采样器。
  * **升级 DXC + SM 6.x**：了解现代 HLSL 编译链与 Bindless / Wave 操作。
  * **GPU-Driven 入门**：Compute 视锥剔除 + **`UAV Barrier`** + **`ExecuteIndirect`** 渲染上千实例。
  * **GPU Timestamp 计时**：补齐 `READBACK` 堆 + `ID3D12QueryHeap`，测出每个 Pass 真实 GPU 毫秒耗时。
* **跨平台拓展（约 2 周）**：顺手对照 DX12 速通 **Vulkan** 核心概念（90% 同构，但能打开 Linux / Android / 机器人仿真 / 推理后端的大门）。
* **阶段验收标准**：能不看教程独立说出帧资源环、Descriptor Heap、Barrier、Compute 线程组的硬件意义，并能用 RenderDoc 解释任意一个 Pass 的输入输出。

---

### Phase 2（第 4 ~ 8 个月）：补齐系统 C++ 底座 + CUDA 算子优化实战
* **为什么现在切 CUDA 最合适**：你此时已经靠 DX12 建立了 GPU 并行直觉，再看 CUDA 会觉得非常亲切，只差补齐“显存带宽极致压榨”的视角。
* **必补技术栈**：
  1. **系统级 C++ 与 Linux 开发环境**：现代 C++（内存池、对象生命周期、无锁队列/多线程并发、DOD / SoA vs AoS）、CMake、WSL2 / Linux + `gcc/clang` + Git。
  2. **CUDA C++ 基础 → 进阶优化**：
     * 吃透线程索引、Global Memory 合并访存（Coalescing）、Shared Memory Bank Conflict、Warp Shuffle 归约、异步拷贝与 CUDA Stream 重叠。
     * **必做基准练手（配合 Nsight Compute 抓性能）**：
       * Vector Add / Reduce / Transpose（练带宽与 Bank Conflict）
       * **SGEMM / HGEMM 矩阵乘法**（从 Naive 一步步优化到接近 cuBLAS：分块 → Shared Memory → 寄存器分块 → 向量化 `float4` → 双缓冲流水线，画出 **7 步提速对比图**！）
       * Softmax / LayerNorm / 简化版 FlashAttention（对接大模型推理真需求）。
  3. **Python + PyTorch 基础（够用即可）**：能用 PyTorch 写对拍参考实现、并用 `torch.utils.cpp_extension` 把自己写的 CUDA 算子编进去做精度与耗时校验。
* **阶段验收标准**：能看着 **Nsight Compute** 的 Roofline 图和 Memory Throughput，说出某个算子是 **Compute-bound** 还是 **Memory-bound**，以及下一步优化方向。

---

### Phase 3（第 9 ~ 15 个月）：打造 1 ~ 2 个决定简历段位的硬核代表作
> **原则**：宁可把 **1 个** 项目做到有真实压测数据、有对比图表、有排坑记录，也不要做 5 个半吊子 Demo。根据届时的兴趣三选一（推荐 **A** 或 **B**）：

* **方向 A：CG × AI 黄金交叉（最推荐，最能体现差异化）**
  * **项目**：用 DX12/Vulkan + CUDA 或 Compute Shader 从零实现 **3D Gaussian Splatting (3DGS) 实时光栅化渲染器**。
  * **技术含金量**：同时覆盖图形管线、GPU Radix Sort、Tile-based 并行光栅化、显存带宽优化、与官方 CUDA 版对比的帧率与显存 Profiling 报告。
* **方向 B：偏 AI Infra / 推理加速（面向更宽的 Infra 岗位池）**
  * **项目**：轻量级 **C++ / CUDA 推理引擎**（如基于 GGUF/ONNX 跑通小型 Transformer 推理）。
  * **技术含金量**：实现 KV Cache 显存管理、手写融合算子（Fused RMSNorm / RoPE / FlashAttention / INT8 或 FP16 GEMM），用 Nsight Systems + Compute 给出端到端 TTFT / TPOT 提速报告。
* **方向 C：偏传统硬核图形 / 引擎架构**
  * **项目**：具备 **RenderGraph + PBR + Shadow + GPU-Driven 剔除** 的小型现代渲染器 + 深入剖析 UE5 `RDG` / `Nanite` 源码文章。

---

### Phase 4（第 16 ~ 24 个月）：实习抢跑、压测打磨与双简历策略
* **关键时间节点提醒**：**不要等到第 24 个月才投简历！** 第 **14 ~ 18 个月** 就必须开始投递**暑期实习 / 日常实习**（一份大厂图形或 AI Infra 实习的权重远大于十个个人玩具项目）。
* **准备两版简历**（底层复用同一个核心项目，但侧重点不同）：
  * **版本 1（AI Infra / GPU 计算）**：突出 CUDA 算子优化数据、Nsight Profiling、显存/带宽、C++ 并发与系统底座。
  * **版本 2（引擎 / 实时渲染 / 仿真）**：突出 DX12/Vulkan 管线、RenderDoc/PIX 优化、多线程帧资源架构、3DGS/GPU-Driven。
* **高频面试八股必刷清单**：C++ 对象模型与内存管理、多线程与锁/无锁、操作系统虚拟内存与缓存、GPU 体系结构（SM/Warp/Cache/显存带宽）、图形管线/数学基础（CG 岗）、Roofline 模型与算子瓶颈分析（Infra 岗）。

---

## 3. GitHub 仓库架构与运营建议

**可以建库，而且越早越好！** 但避开一个常见坑：**不要建一个空洞的“计划清单 / Flag 仓库”**，面试官更想看到**持续迭代的代码、抓帧截图、量化基准数据和真实排坑过程**。

推荐采用 **“1 个总索引笔记库 + 2~3 个可运行硬核项目库”** 的矩阵结构：

### 仓库 1：`gpu-engineering-notes`（或直接用 GitHub Profile 仓库 `<username>/<username>`）
作为你的**研究方向名片 + 工程日志本**，目录建议：
```text
gpu-engineering-notes/
├── README.md                  # 简述研究方向（CG × GPU Compute / AI Infra）+ 置顶项目链接
├── roadmap/
│   └── 2-year-plan.md         # 本路线图的精简对外版 + 进度勾选
├── dx12-notes/                # Lesson 01~08 学习笔记 + RenderDoc 抓帧截图 + 排坑总结
├── cuda-notes/                # CUDA 算子优化笔记 + Nsight Compute 截图 + 提速曲线
└── readings/                  # 论文 / 源码剖析笔记（如 3DGS、FlashAttention、UE5 RDG）
```

### 仓库 2：本工程 `D3D12`（阶段一作品）
* 保持当前按课提交的干净 Commit 历史。
* 学完后给每个场景补一张运行截图或 GIF 放进 `README.md`，并在末尾附上 1~2 篇你的 RenderDoc 实测分析。

### 仓库 3：下一阶段主力项目库（阶段二/三新建）
* 例如 `cuda-ops-bench`（带 Benchmark 脚本与自动化精度对拍的算子库）
* 或 `tiny-3dgs-renderer`（带效果对比与帧耗 Profiling 的 3DGS 渲染器）

### 面试官点开 GitHub 最在意的 4 个加分项
1. **一眼能跑通**：清晰的构建步骤（CMake 或 VS 解决方案）和依赖说明。
2. **有图有真相**：效果图、GIF、RenderDoc 管线图、Nsight Compute 截图。
3. **量化数据说话**：例如“优化前 `1.8 ms` → 优化后 `0.24 ms`，达到 cuBLAS `82%` 峰值带宽”，远胜于十句“精通优化”。
4. **干净的工程习惯**：规范的 Commit 信息、零警告构建、真实的踩坑与解决记录（证明确实是你自己做的，而不是纯 AI 复制粘贴）。

---

## 4. 其它 4 条防走偏实用建议

1. **用 AI 加速，但别外包思考**：以后写样板代码、CMake、测试脚本大胆交给 AI；但 **核心算法手写、Bug 亲手排查、Profiler 截图亲眼分析**——这三件事绝不能省。
2. **别在 DX12 基础 Demo 上磨超过 6 周**：当前 8 课吃透的目的是“建立 GPU 心智模型”，拿到入场券就及时往 CUDA / 进阶特性推进，避免陷入“永无止境学基础”的舒适区。
3. **坚持写短小精悍的“实验报告”**：每完成一个阶段，花 30 分钟把“做了什么假设 → 改了什么代码 → 抓帧/计时数据怎么变”写进 `gpu-engineering-notes`。两年攒下来就是一份碾压同届的公开技术档案。
4. **英语与一手资料**：尽早养成直接读 **NVIDIA CUDA Programming Guide、Nsight 文档、Microsoft D3D12 Docs、SIGGRAPH/arXiv 原文** 的习惯，配合 AI 辅助翻译理解，信息差能领先大多数人。
