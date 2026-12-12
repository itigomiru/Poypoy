// Mesh.cpp : バッファ作成とドローコールの実装
#include "Graphics/Mesh.h"

#include "Core/Log.h"

using Microsoft::WRL::ComPtr;

Mesh::~Mesh() {
    Shutdown();
}

bool Mesh::Initialize(ID3D11Device* device,
                      const void* vertices, u32 vertexCount, u32 vertexStride,
                      const void* indices, u32 indexCount, DXGI_FORMAT indexFormat) {
    if (!device) {
        Log::Error("Mesh::Initialize : device is null.");
        return false;
    }

    if (vertices && vertexCount > 0 && vertexStride > 0) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = vertexCount * vertexStride;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = 0;
        bd.MiscFlags = 0;
        bd.StructureByteStride = 0;

        D3D11_SUBRESOURCE_DATA sd{};
        sd.pSysMem = vertices;
        sd.SysMemPitch = vertexStride;
        sd.SysMemSlicePitch = 0;

        if (FAILED(device->CreateBuffer(&bd, &sd, vertexBuffer_.ReleaseAndGetAddressOf()))) {
            Log::Error("Mesh::CreateBuffer(vertex) failed.");
            return false;
        }
        vertexStride_ = vertexStride;
    }

    if (indices && indexCount > 0) {
        const u32 indexByteSize = (indexFormat == DXGI_FORMAT_R16_UINT) ? 2u : 4u;

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = indexCount * indexByteSize;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        bd.CPUAccessFlags = 0;
        bd.MiscFlags = 0;
        bd.StructureByteStride = 0;

        D3D11_SUBRESOURCE_DATA sd{};
        sd.pSysMem = indices;
        sd.SysMemPitch = 0;
        sd.SysMemSlicePitch = 0;

        if (FAILED(device->CreateBuffer(&bd, &sd, indexBuffer_.ReleaseAndGetAddressOf()))) {
            Log::Error("Mesh::CreateBuffer(index) failed.");
            return false;
        }
        indexFormat_ = indexFormat;
        indexCount_  = indexCount;
    }

    return true;
}

void Mesh::Draw(ID3D11DeviceContext* context) {
    if (!context || !indexBuffer_) return;

    const u32 stride = vertexStride_;
    const u32 offset = 0;
    context->IASetVertexBuffers(0, 1, vertexBuffer_.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(indexBuffer_.Get(), indexFormat_, 0);
    context->IASetPrimitiveTopology(topology_);
    context->DrawIndexed(indexCount_, 0, 0);
}

void Mesh::Shutdown() {
    vertexBuffer_.Reset();
    indexBuffer_.Reset();
    vertexStride_ = 0;
    indexCount_ = 0;
}
