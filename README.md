# D3D12 场景化实战学习项目

面向已有 **X_Jun `DirectX11-With-Windows-SDK`** 基础的学习者设计的 DirectX 12 源码学习工程。  
特点：**极简透明底座（不黑盒封装）+ 8 个独立自包含应用场景 + 逐行中文注释 + 运行时 HLSL 热重载 + Git 分课提交**。

> 详细学习步骤、逐课实操实验与 RenderDoc 抓帧指南请阅读 **[LEARN_D3D12.md](LEARN_D3D12.md)**。  
> 两年期 **CG × GPU Compute / AI Infra 双轨路线图与 GitHub 建库建议** 请阅读 **[ROADMAP.md](ROADMAP.md)**。

---

## 快速运行

1. 使用 **Visual Studio 2022** 打开 [D3D12.sln](D3D12.sln)。
2. 配置选择 **`Debug | x64`**（会自动开启 D3D12 Debug Layer、`ID3D12InfoQueue` 自动断错与 `ReportLiveObjects` 泄漏检查）。
3. 按 **`F5`** 编译运行。

---

## 8 大应用场景（按 1~8 实时切换）

| 按键 | 课程 | 核心知识点 | 交互对比开关 |
| :--- | :--- | :--- | :--- |
| `1` | **Lesson 01** 清屏与命令录制 | `CommandList` 录制、`PRESENT <-> RENDER_TARGET` 屏障 | `Space` 暂停变色 |
| `2` | **Lesson 02** 最小渲染管线 | `Upload -> Default`、最小 `RootSignature`、双 `PSO` | `T` 切换实体 / 线框 PSO |
| `3` | **Lesson 03** 纹理贴图（修正版 `D3D12Ez`） | `256B/512B` 对齐上传、`SHADER_VISIBLE` 堆、`RootConstants` / `DescriptorTable` / `StaticSampler` | `T` 切换 1x / 3x UV 平铺 |
| `4` | **Lesson 04** 3D 旋转立方体 | `IndexBuffer`、256B 对齐持久映射 `Root CBV`、`DSV` 深度缓冲与 `OnResize` | `T` 开关深度测试 / `F` 线框 |
| `5` | **Lesson 05** 双帧异步并行 + 光照 | 真正异步 `FrameResources`（每帧独立 Allocator / CB / Fence）、Blinn-Phong 光照 | `T` 高光开关 / `F` 灯光旋转 |
| `6` | **Lesson 06** 离屏渲染（RTT）与后处理 | 双 Pass、`RTV <-> SRV` 状态屏障、无 VBV 全屏三角形 | `F` 切换 5 种滤镜（含 Sobel） |
| `7` | **Lesson 07** Compute Shader 动态纹理 | `Compute PSO`、`UAV/SRV` 共堆、`Dispatch`、`UAV -> SRV` 同步 | `F` 切换等离子 / Julia 分形 / 雷达 |
| `8` | **Lesson 08** 实例化渲染 + 自由相机 | `Root SRV (StructuredBuffer)`、1 次 `DrawIndexedInstanced` 画 400 立方体 | 右键+`WASD/EQ` 漫游 / `F` 队形 / `C` 重置 |

---

## 通用快捷键

* **`1` ~ `8`**：实时切换学习场景（自动 `FlushGPU()` 并安全释放旧场景资源）
* **`R`**：热重载当前场景（修改 `.hlsl` 后无需重编 C++，按 `R` 立刻生效）
* **`Space`**：暂停 / 恢复动画
* **`F11`**：无边框全屏切换
* **`ESC`**：退出程序（Debug 下退出时检查是否有未释放 COM 对象）
* **断点直达某课**：修改 [main.cpp](main.cpp) 顶部 `constexpr int kDefaultLesson = 1;` 即可启动直达对应场景。

---

## 目录结构

```text
├── Core/       # 透明底座（设备/调试层/InfoQueue/DPI窗口/输入/运行时HLSL编译/WIC图片加载）
├── Lessons/    # 8 个自包含场景，每个文件直接写原生 D3D12 API 并附带中文导读
├── Shaders/    # 按课程分目录存放的 HLSL（支持按 R 热重载）
├── Assets/     # 示例贴图资源
├── LEARN_D3D12.md  # 保姆级逐课实操手册（Core精读顺序、实验、RenderDoc抓帧、排坑指南）
├── ROADMAP.md      # 两年期 CG × GPU Compute / AI Infra 双轨路线图与 GitHub 建库建议
└── main.cpp    # 入口与实时切课主循环
```

---

## 致谢与参考
* 参考骨架与示例贴图源自 [D3D12Ez](https://github.com/Ohjurot/D3D12Ez)（已修正其中 6 处工程坑点，详见手册）。
* DX11→DX12 概念对照衔接自 X_Jun 的 `DirectX11-With-Windows-SDK` 教程。
