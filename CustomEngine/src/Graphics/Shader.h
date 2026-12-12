// Shader.h : HLSL コンパイルと頂点/ピクセルシェーダー・入力レイアウト・定数バッファの管理
#pragma once

#include <wrl/client.h>
#include <d3d11.h>
#include <string>

#include "Core/Types.h"

class Shader {
public:
    Shader() = default;
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    bool Initialize(ID3D11Device* device,
                    const std::string& hlslPath,
                    const char* vsEntry,
                    const char* psEntry,
                    const D3D11_INPUT_ELEMENT_DESC* inputDescs,
                    u32 inputCount,
                    u32 constantBufferSize);

    void Apply(ID3D11DeviceContext* context);
    void SetPerFrameData(ID3D11DeviceContext* context, const void* data, u32 size);
    void Shutdown();

private:
    bool CompileShader(const std::string& source, const std::string& path, const char* entry,
                       const char* target, Microsoft::WRL::ComPtr<ID3DBlob>& outBlob);

    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>  pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>  inputLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer>       constantBuffer_;

    u32 constantSize_ = 0;
};
