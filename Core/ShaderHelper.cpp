#include <Core/ShaderHelper.h>
#include <Core/DXHelper.h>

#include <cstdio>

namespace ShaderHelper
{
    bool CompileShaderFromFile(
        const std::wstring& relativePath,
        const char* entryPoint,
        const char* target,
        ComPtr<ID3DBlob>& outBlob)
    {
        const std::wstring fullPath = DXHelper::ResolveProjectPath(relativePath);

        UINT compileFlags = 0;
#ifdef _DEBUG
        // Debug 下保留调试信息并关闭优化，方便用 RenderDoc / PIX 单步调试 HLSL
        compileFlags = D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

        ComPtr<ID3DBlob> errorBlob;
        const HRESULT hr = D3DCompileFromFile(
            fullPath.c_str(),
            nullptr,
            D3D_COMPILE_STANDARD_FILE_INCLUDE, // 允许 HLSL 内使用 #include
            entryPoint,
            target,
            compileFlags,
            0,
            outBlob.ReleaseAndGetAddressOf(),
            errorBlob.ReleaseAndGetAddressOf()
        );

        if (FAILED(hr))
        {
            char pathUtf8[512]{};
            WideCharToMultiByte(CP_UTF8, 0, fullPath.c_str(), -1, pathUtf8, sizeof(pathUtf8), nullptr, nullptr);
            std::fprintf(stderr, "[ShaderHelper] 编译着色器失败: %s (入口=%s, 目标=%s, HR=0x%08X)\n",
                pathUtf8, entryPoint, target, static_cast<unsigned int>(hr));
            if (errorBlob)
            {
                const char* errText = static_cast<const char*>(errorBlob->GetBufferPointer());
                std::fprintf(stderr, "  编译错误信息:\n%s\n", errText);
                OutputDebugStringA(errText);
            }
            return false;
        }

        return true;
    }
}
