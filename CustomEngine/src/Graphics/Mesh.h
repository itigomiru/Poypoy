// Mesh.h : 頂点/インデックスバッファを所有するメッシュ
#pragma once

#include <wrl/client.h>
#include <d3d11.h>

#include "Core/Types.h"

class Mesh {
public:
    Mesh() = default;
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;

    bool Initialize(ID3D11Device* device,
                    const void* vertices, u32 vertexCount, u32 vertexStride,
                    const void* indices, u32 indexCount, DXGI_FORMAT indexFormat);

    void Draw(ID3D11DeviceContext* context);
    void Shutdown();

    u32 IndexCount() const { return indexCount_; }

private:
    Microsoft::WRL::ComPtr<ID3D11Buffer> vertexBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer_;

    u32 vertexStride_ = 0;
    u32 indexCount_   = 0;
    DXGI_FORMAT indexFormat_ = DXGI_FORMAT_R32_UINT;
    D3D11_PRIMITIVE_TOPOLOGY topology_ = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
};
