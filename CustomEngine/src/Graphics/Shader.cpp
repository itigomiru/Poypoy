// Shader.cpp : HLSL コンパイル・バインドの実装
#include "Graphics/Shader.h"

#include <d3dcompiler.h>
#include <cstdio>

#include "Core/Log.h"

using Microsoft::WRL::ComPtr;

namespace {

    bool ReadAllText(const std::string& path, std::string& out) {
        FILE* fp = nullptr;
        if (fopen_s(&fp, path.c_str(), "rb") != 0 || !fp) {
            Log::Error("Cannot open file: %s", path.c_str());
            return false;
        }
        fseek(fp, 0, SEEK_END);
        const long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (size < 0) { fclose(fp); return false; }
        out.resize(static_cast<size_t>(size));
        const size_t readBytes = fread(&out[0], 1, static_cast<size_t>(size), fp);
        fclose(fp);
        return readBytes == static_cast<size_t>(size);
    }

} // namespace

Shader::~Shader() {
    Shutdown();
}

bool Shader::CompileShader(const std::string& source, const std::string& path, const char* entry,
                           const char* target, ComPtr<ID3DBlob>& outBlob) {
    ComPtr<ID3DBlob> errors;
    outBlob.Reset();
    const HRESULT hr = D3DCompile(
        source.data(), source.size(), path.c_str(), nullptr, nullptr,
        entry, target, 0, 0,
        outBlob.ReleaseAndGetAddressOf(), errors.ReleaseAndGetAddressOf());

    if (FAILED(hr)) {
        if (errors) {
            Log::Error("Shader compile error (%s %s): %s",
                entry, target,
                static_cast<const char*>(errors->GetBufferPointer()));
        } else {
            Log::Error("Shader compile failed (hr=0x%08X).", static_cast<u32>(hr));
        }
        return false;
    }
    return true;
}

bool Shader::Initialize(ID3D11Device* device,
                        const std::string& hlslPath,
                        const char* vsEntry,
                        const char* psEntry,
                        const D3D11_INPUT_ELEMENT_DESC* inputDescs,
                        u32 inputCount,
                        u32 constantBufferSize) {
    if (!device) {
        Log::Error("Shader::Initialize : device is null.");
        return false;
    }

    std::string source;
    if (!ReadAllText(hlslPath, source)) return false;

    ComPtr<ID3DBlob> vsBlob;
    if (!CompileShader(source, hlslPath, vsEntry, "vs_5_0", vsBlob)) return false;

    ComPtr<ID3DBlob> psBlob;
    if (!CompileShader(source, hlslPath, psEntry, "ps_5_0", psBlob)) return false;

    if (FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
            nullptr, vertexShader_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreateVertexShader failed.");
        return false;
    }
    if (FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(),
            nullptr, pixelShader_.ReleaseAndGetAddressOf()))) {
        Log::Error("CreatePixelShader failed.");
        return false;
    }

    if (inputDescs && inputCount > 0) {
        if (FAILED(device->CreateInputLayout(inputDescs, inputCount,
                vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(),
                inputLayout_.ReleaseAndGetAddressOf()))) {
            Log::Error("CreateInputLayout failed.");
            return false;
        }
    }

    if (constantBufferSize > 0) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = constantBufferSize;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        bd.MiscFlags = 0;
        bd.StructureByteStride = 0;

        if (FAILED(device->CreateBuffer(&bd, nullptr, constantBuffer_.ReleaseAndGetAddressOf()))) {
            Log::Error("CreateBuffer(constant) failed.");
            return false;
        }
        constantSize_ = constantBufferSize;
    }

    return true;
}

void Shader::Apply(ID3D11DeviceContext* context) {
    if (!context) return;
    if (inputLayout_)  context->IASetInputLayout(inputLayout_.Get());
    if (vertexShader_) context->VSSetShader(vertexShader_.Get(), nullptr, 0);
    if (pixelShader_)  context->PSSetShader(pixelShader_.Get(), nullptr, 0);
    if (constantBuffer_) {
        context->VSSetConstantBuffers(0, 1, constantBuffer_.GetAddressOf());
        context->PSSetConstantBuffers(0, 1, constantBuffer_.GetAddressOf());  // PSも同じ b0 を参照
    }
}

void Shader::SetPerFrameData(ID3D11DeviceContext* context, const void* data, u32 size) {
    if (!context || !constantBuffer_) return;
    if (size > constantSize_) size = constantSize_;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(constantBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    memcpy(mapped.pData, data, size);
    context->Unmap(constantBuffer_.Get(), 0);
}

void Shader::Shutdown() {
    vertexShader_.Reset();
    pixelShader_.Reset();
    inputLayout_.Reset();
    constantBuffer_.Reset();
    constantSize_ = 0;
}
