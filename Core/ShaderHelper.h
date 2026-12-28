#pragma once

#include <Core/WinInclude.h>

#include <string>

// ============================================================================
// Core/ShaderHelper.h —— 运行时 HLSL 着色器编译辅助
// ----------------------------------------------------------------------------
// 【为什么本学习项目采用“运行时 D3DCompileFromFile”而不是“VS 离线编译 .cso”？】
//   1. 与你熟悉的 X_Jun DX11 课程一致，上手零门槛。
//   2. 学习时修改完 .hlsl 文件，不用重新编译 C++ 工程，直接按键盘 R 就能热重载看到效果！
//   3. 无需给每节课往 .vcxproj 里塞一堆复杂的 <FxCompile> XML 配置。
//   4. 缺点是 D3DCompileFromFile (FXC) 最高只支持 Shader Model 5.1；
//      等将来你学 Mesh Shader / 光线追踪 / SM 6.x 时，再切到离线 dxc.exe 编译成 .cso 即可。
// ============================================================================
namespace ShaderHelper
{
    bool CompileShaderFromFile(
        const std::wstring& relativePath,
        const char* entryPoint,
        const char* target,
        ComPtr<ID3DBlob>& outBlob
    );
}
