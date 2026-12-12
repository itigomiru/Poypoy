// Engine.cpp : ウィンドウ・ゲームループ・初期化処理の実装
#include "Engine/Engine.h"

#include <string>
#include <cstddef>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <vector>
#include <wrl/client.h>

#include <objbase.h>
#include <wincodec.h>

#include "Core/Config.h"
#include "Core/Log.h"
#include "Core/String.h"

namespace {
    const wchar_t* kWindowClassName = L"CustomEngineWindowClass";
    const f32      kOrbitRadius     = 3.0f;
    const f32      kOrbitHeight     = 0.60f;
    const f32      kMaxDeltaTime    = 0.05f;
}

Engine::Engine() = default;

Engine::~Engine() {
    Shutdown();
}

bool Engine::Initialize(HINSTANCE instance, s32 cmdShow) {
    instance_ = instance;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = Engine::WndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kWindowClassName;
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);

    if (!RegisterClassExW(&wc)) {
        Log::Error("RegisterClassExW failed (gle=%d).", GetLastError());
        return false;
    }

    hwnd_ = CreateWindowExW(
        0, kWindowClassName, Config::kWindowTitle, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, Config::kWindowWidth, Config::kWindowHeight,
        nullptr, nullptr, instance, this);

    if (!hwnd_) {
        Log::Error("CreateWindowExW failed (gle=%d).", GetLastError());
        return false;
    }

    ShowWindow(hwnd_, cmdShow);
    UpdateWindow(hwnd_);
    Log::Info("Window created.");

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const u32 cw = static_cast<u32>(rc.right - rc.left);
    const u32 ch = static_cast<u32>(rc.bottom - rc.top);

    Log::Info("Before device init (client=%ux%u).", cw, ch);
    if (!device_.Initialize(hwnd_, cw, ch)) return false;
    camera_.UpdateAspect(cw, ch);

    if (!InitializeComAndTextures()) return false;

    Log::Info("Before resources init.");
    if (!InitializeResources()) return false;

    InitializeModelResources();   // 失敗しても非致命(三角形フォールバック)

    Log::Info("Engine initialized.");
    return true;
}

bool Engine::InitializeResources() {
    const std::string shaderPath =
        std::string(Config::kShadersPath) + "/" + Config::kBasicShaderFile;

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, position)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(Vertex, color)),    D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };

    if (!shader_.Initialize(device_.GetDevice(), shaderPath, "VSMain", "PSMain",
            layout, 2, static_cast<u32>(sizeof(Math::Float4x4)))) {
        return false;
    }

    const Vertex vertices[] = {
        { { -0.70f, -0.70f, 0.0f }, { 1.00f, 0.20f, 0.20f } },
        { {  0.70f, -0.70f, 0.0f }, { 0.20f, 1.00f, 0.20f } },
        { {  0.00f,  0.70f, 0.0f }, { 0.30f, 0.50f, 1.00f } },
    };
    const u32 indices[] = { 0, 1, 2 };

    if (!mesh_.Initialize(device_.GetDevice(), vertices, 3, static_cast<u32>(sizeof(Vertex)),
            indices, 3, DXGI_FORMAT_R32_UINT)) {
        return false;
    }

    if (!renderer_.Initialize(&device_, &shader_, &mesh_)) return false;

    camera_.SetPosition({ 0.0f, 0.0f, -kOrbitRadius });
    camera_.SetTarget({ 0.0f, 0.0f, 0.0f });
    return true;
}

std::string Engine::GenerateProbeObjIfMissing() {
    const std::string dir = "data/Models";
    const std::string obj = dir + "/probe.obj";
    const std::string mtl = dir + "/probe.mtl";

    if (std::filesystem::exists(obj)) return obj;

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    {
        std::ofstream f(mtl, std::ios::binary);
        f << "newmtl M0\nKd 1.0 0.30 0.30\nmap_Kd ../Textures/probe.bmp\n"
          << "newmtl M1\nKd 0.30 1.0 0.30\nd 0.35\n"
          << "newmtl M2\nKd 0.30 0.50 1.0\nd 0.55\n";
    }

    {
        // UV を持つ立方体: vt を 4 点用意し各面頂点へ巡回適用して [0,1] を張る
        const int faces[12][4] = {  // {c0,c1,c2,normalIdx(0-based)} 面は (a,b,c) の 2 三角形を順に出す
            {0,1,2,0}, {0,2,3,0}, {4,6,5,1}, {4,7,6,1},   // M0 (vn 0,1)
            {0,5,1,2}, {0,4,5,2}, {3,6,7,3}, {3,2,6,3},   // M1 (vn 2,3)
            {0,7,4,4}, {0,3,7,4}, {1,5,6,5}, {1,6,2,5}    // M2 (vn 4,5)
        };
        std::ofstream f(obj, std::ios::binary);
        f << "# CustomEngine probe cube (generated, with UV)\n"
          << "mtllib probe.mtl\n"
          // corners
          << "v -1 -1 -1\nv  1 -1 -1\nv  1  1 -1\nv -1  1 -1\n"
          << "v -1 -1  1\nv  1 -1  1\nv  1  1  1\nv -1  1  1\n"
          // normals
          << "vn 0 0 -1\nvn 0 0  1\nvn 0 -1 0\nvn 0  1 0\nvn -1 0 0\nvn  1 0 0\n"
          // texcoords (uv 範囲 [0,1])
          << "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n";
        int ref = 0;
        for (int i = 0; i < 12; ++i) {
            if ((i % 4) == 0) {
                f << "g faces" << (i / 4) << "\nusemtl M" << (i / 4) << "\n";
            }
            const int* fc = faces[i];
            const int n = fc[3] + 1;   // vn は 1-based
            const int t0 = 1 + ((ref++) % 4);
            const int t1 = 1 + ((ref++) % 4);
            const int t2 = 1 + ((ref++) % 4);
            f << "f " << (fc[0] + 1) << "/" << t0 << "/" << n
              << " "  << (fc[1] + 1) << "/" << t1 << "/" << n
              << " "  << (fc[2] + 1) << "/" << t2 << "/" << n << "\n";
        }
    }
    Log::Info("Generated probe model: %s", obj.c_str());
    return obj;
}

bool Engine::InitializeComAndTextures() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hr)) {
        comInitialized_ = true;
    } else {
        Log::Warn("CoInitializeEx failed (hr=0x%08X); textures may fail.", static_cast<u32>(hr));
    }
    if (!resources_.Initialize(device_.GetDevice())) return false;
    return true;
}

std::string Engine::GenerateProbeTextureIfMissing() {
    const std::string dir  = "data/Textures";
    const std::string path = dir + "/probe.bmp";
    if (std::filesystem::exists(path)) return path;

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    const UINT w = 32, h = 32, bpp = 4;
    std::vector<u8> img(static_cast<size_t>(w) * h * bpp);
    for (UINT y = 0; y < h; ++y) {
        for (UINT x = 0; x < w; ++x) {
            const size_t i = (static_cast<size_t>(y) * w + x) * bpp;
            const bool checker = (((x / 8) + (y / 8)) % 2) == 0;
            if (checker) { img[i] = 200; img[i + 1] = 200; img[i + 2] = 200; }
            else         { img[i] = 40;  img[i + 1] = 80;  img[i + 2] = 160; }
            img[i + 3] = 255;
        }
    }

    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)))) {
        Log::Warn("probe texture: WIC factory failed."); return path;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatBmp, nullptr, &encoder))) {
        Log::Warn("probe texture: encoder failed."); return path;
    }
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(&stream))) {
        Log::Warn("probe texture: stream failed."); return path;
    }
    const std::wstring widePath = Str::Utf8ToWide(path);
    if (FAILED(stream->InitializeFromFilename(widePath.c_str(), GENERIC_WRITE))) {
        Log::Warn("probe texture: stream init failed."); return path;
    }
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) {
        Log::Warn("probe texture: encoder init failed."); return path;
    }
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr))) {
        Log::Warn("probe texture: frame failed."); return path;
    }
    frame->Initialize(nullptr);   // エンコード既定オプション
    frame->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    frame->WritePixels(h, w * bpp, static_cast<UINT>(img.size()), reinterpret_cast<BYTE*>(img.data()));
    frame->Commit();
    encoder->Commit();

    Log::Info("Generated probe texture: %s", path.c_str());
    return path;
}

bool Engine::InitializeModelResources() {
    const std::string shaderPath = std::string(Config::kShadersPath) + "/Model.hlsl";

    const D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(ModelData::LitVertex, position)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, static_cast<UINT>(offsetof(ModelData::LitVertex, normal)),   D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, static_cast<UINT>(offsetof(ModelData::LitVertex, texCoord)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    // HLSL の PerFrame と一致: ViewProj + Model + (lightDir+_pad) + baseColor
    const u32 cbSize = static_cast<u32>(
        sizeof(Math::Float4x4) * 2 + sizeof(Math::Float4) * 2);

    if (!modelShader_.Initialize(device_.GetDevice(), shaderPath, "VSMain", "PSMain", layout, 3, cbSize)) {
        Log::Error("InitializeModelResources: model shader init failed.");
        return false;
    }

    // テクスチャは obj/mtl が参照するため先に生成しておく
    GenerateProbeTextureIfMissing();
    const std::string objPath = GenerateProbeObjIfMissing();

    loadedModel_ = resources_.LoadModel(objPath);
    if (!loadedModel_) {
        Log::Warn("InitializeModelResources: model load failed (triangle fallback in use).");
        return false;
    }
    // キャッシュ検証: 同一パスを再要求しても同じオブジェクトが返ることを確認
    if (loadedModel_ == resources_.LoadModel(objPath)) {
        Log::Info("Model cache verified: second request returned same pointer.");
    } else {
        Log::Error("Model cache MISBEHAVED: second request returned different pointer.");
    }

    // シーン階層を構築: ルートグループ配下に 2 インスタンス(単位 / 回転・縮小・移動)
    scene_.Clear();
    const s32 root = scene_.AddNode(Math::Float4x4::Identity(), -1);
    const s32 n0 = scene_.AddNode(Math::Float4x4::Identity(), root);
    scene_.SetModel(n0, loadedModel_);
    Math::Float4x4 rotScale = Math::Float4x4::Multiply(
        Math::Float4x4::RotationY(0.6f), Math::Float4x4::Scale({ 0.6f, 0.6f, 0.6f }));
    const s32 n1 = scene_.AddNode(
        Math::Float4x4::Multiply(rotScale, Math::Float4x4::Translation({ 2.4f, 0.5f, 0.3f })), root);
    scene_.SetModel(n1, loadedModel_);
    Log::Info("Scene built: %d nodes (root + %d model instances).",
        scene_.NodeCount(), scene_.NodeCount() - 1);

    // ノード階層TRSの実データ検証(自動生成 glTF+bin: Root translate(0,0,-2) + TriNode translate(10,1,0))
    VerifyHierarchyWithGltf();   // 非致命
    VerifySceneHierarchy();      // 非致命
    VerifyTextureUV();           // 非致命
    return true;
}

bool Engine::VerifyHierarchyWithGltf() {
    const std::string dir  = "data/Models";
    const std::string gltfPath = dir + "/probe_nodes.gltf";
    const std::string binPath  = dir + "/probe_nodes.bin";

    if (!std::filesystem::exists(gltfPath)) {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        // buffer: POSITION 3xVEC3 float32(36B) + indices 3xUint16(6B) = 42B
        const float      pos[9] = { 0,0,0, 1,0,0, 0,1,0 };
        const unsigned short idx[3] = { 0,1,2 };
        {
            std::ofstream f(binPath, std::ios::binary);
            f.write(reinterpret_cast<const char*>(pos), sizeof(pos));
            f.write(reinterpret_cast<const char*>(idx), sizeof(idx));
        }
        // Root: translate(0,0,-2) / TriNode(=mesh) : translate(10,1,0) (glTF は column-major)
        static const char* kJson =
            "{\n"
            "  \"asset\": { \"version\": \"2.0\", \"minVersion\": \"2.0\" },\n"
            "  \"scene\": 0,\n"
            "  \"scenes\": [ { \"nodes\": [0] } ],\n"
            "  \"nodes\": [\n"
            "    { \"name\": \"Root\", \"children\": [1], \"matrix\": [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,-2,1] },\n"
            "    { \"name\": \"TriNode\", \"mesh\": 0, \"matrix\": [1,0,0,0, 0,1,0,0, 0,0,1,0, 10,1,0,1] }\n"
            "  ],\n"
            "  \"meshes\": [ { \"name\": \"Tri\", \"primitives\": [ { \"attributes\": { \"POSITION\": 0 }, \"indices\": 1, \"material\": 0 } ] } ],\n"
            "  \"materials\": [ { \"name\": \"Base\", \"pbrMetallicRoughness\": { \"baseColorFactor\": [1,0,0,1], \"metallicFactor\": 0.0, \"roughnessFactor\": 0.9 } } ],\n"
            "  \"accessors\": [\n"
            "    { \"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"min\": [0,0,0], \"max\": [1,1,0] },\n"
            "    { \"bufferView\": 1, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\" }\n"
            "  ],\n"
            "  \"bufferViews\": [\n"
            "    { \"buffer\": 0, \"byteOffset\": 0, \"byteLength\": 36 },\n"
            "    { \"buffer\": 0, \"byteOffset\": 36, \"byteLength\": 6 }\n"
            "  ],\n"
            "  \"buffers\": [ { \"uri\": \"probe_nodes.bin\", \"byteLength\": 42 } ]\n"
            "}\n";
        std::ofstream f(gltfPath, std::ios::binary);
        f << kJson;
        Log::Info("Generated hierarchy glTF: %s", gltfPath.c_str());
    }

    Model* m = resources_.LoadModel(gltfPath);
    if (!m) { Log::Warn("VerifyHierarchyWithGltf: load failed."); return false; }
    // ローカルの三角形(min(0,0,0)/max(1,1,0))の AABB中心 = (0.5,0.5,0)
    // 階層合成 translate(10,1,-2) をベイクした期待中心 = (10.5, 1.5, -2)
    const Math::Float3& c = m->Center();
    const f32 eps = 0.01f;
    const bool ok = std::fabs(c.x - 10.5f) < eps && std::fabs(c.y - 1.5f) < eps;
    Log::Info("Hierarchy glTF center=(%.3f,%.3f,%.3f) expect(10.500,1.500,-2.000) %s",
        c.x, c.y, c.z, ok ? "OK" : "FAIL");
    if (!ok) Log::Warn("Hierarchy verification FAILED - node transforms may be wrong.");
    return ok;
}

bool Engine::VerifySceneHierarchy() {
    Scene test;
    const s32 g = test.AddNode(Math::Float4x4::Translation({ 5.0f, 0.0f, 0.0f }), -1); // 親
    const s32 c = test.AddNode(Math::Float4x4::Translation({ 2.0f, 0.0f, 0.0f }), g);  // 子
    const Math::Float3 p = Math::TransformPoint(test.WorldMatrix(c), Math::Float3{ 0,0,0 });
    const f32 eps = 1e-4f;
    const bool ok = std::fabs(p.x - 7.0f) < eps && std::fabs(p.y) < eps && std::fabs(p.z) < eps;
    Log::Info("Scene hierarchy: childWorldPos(%.3f,%.3f,%.3f) expect(7.000,0.000,0.000) %s",
        p.x, p.y, p.z, ok ? "OK" : "FAIL");
    if (!ok) Log::Warn("Scene hierarchy verification FAILED.");
    return ok;
}

bool Engine::VerifyTextureUV() {
    if (!loadedModel_) return false;
    f32 minU = 1e9f, maxU = -1e9f, minV = 1e9f, maxV = -1e9f;
    bool anyUv = false;
    for (const auto& sm : loadedModel_->SubMeshes()) {
        if (sm.uvMax.x < sm.uvMin.x) continue;   // UV 無しはスキップ
        anyUv = true;
        minU = std::min(minU, sm.uvMin.x); maxU = std::max(maxU, sm.uvMax.x);
        minV = std::min(minV, sm.uvMin.y); maxV = std::max(maxV, sm.uvMax.y);
    }
    const f32 eps = 0.01f;
    const bool ok = anyUv &&
        (maxU - minU) > (1.0f - eps) && (maxV - minV) > (1.0f - eps);
    Log::Info("Texture UV span: u[%.3f..%.3f] v[%.3f..%.3f] %s",
        minU, maxU, minV, maxV, ok ? "OK" : "FAIL");
    if (!ok) Log::Warn("TextureUV verification FAILED - uv may not be loaded.");
    return ok;
}

void Engine::Update(f32 dt) {
    orbitAngle_ += dt;
    const f32 c = std::cos(orbitAngle_);
    const f32 s = std::sin(orbitAngle_);
    camera_.SetPosition({ s * kOrbitRadius, kOrbitHeight, -c * kOrbitRadius });
    camera_.SetTarget({ 0.0f, 0.0f, 0.0f });
}

void Engine::Render() {
    if (loadedModel_) {
        device_.Clear(Config::kClearRed, Config::kClearGreen, Config::kClearBlue,
                      Config::kClearAlpha, Config::kClearDepth);
        const Math::Float3 lightDir = Math::Float3::Normalize({ 0.2f, 0.8f, 0.6f });
        scene_.Render(renderer_, modelShader_, camera_, resources_.DefaultTexture(), lightDir);
    } else {
        renderer_.Render(camera_,
            Config::kClearRed, Config::kClearGreen, Config::kClearBlue, Config::kClearAlpha,
            Config::kClearDepth);
    }
    device_.Present(true);
}

s32 Engine::Run() {
    LARGE_INTEGER freq, prev, cur;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    bool running = true;
    while (running) {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (!running) break;

        QueryPerformanceCounter(&cur);
        f32 dt = static_cast<f32>(cur.QuadPart - prev.QuadPart) / static_cast<f32>(freq.QuadPart);
        prev = cur;
        if (dt > kMaxDeltaTime) dt = kMaxDeltaTime;

        Update(dt);
        Render();
    }
    return 0;
}

bool Engine::SmokeTest(HINSTANCE instance) {
    if (!Initialize(instance, SW_HIDE)) return false;
    Update(0.0f);
    Render();
    Shutdown();
    Log::Info("Smoke test passed.");
    return true;
}

void Engine::OnResize(u32 width, u32 height) {
    device_.Resize(width, height);
    camera_.UpdateAspect(width, height);
}

LRESULT CALLBACK Engine::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Engine* self = nullptr;
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<Engine*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<Engine*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) return self->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT Engine::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        OnResize(static_cast<u32>(LOWORD(lParam)), static_cast<u32>(HIWORD(lParam)));
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void Engine::Shutdown() {
    renderer_.Shutdown();
    mesh_.Shutdown();
    shader_.Shutdown();
    modelShader_.Shutdown();
    loadedModel_ = nullptr;      // resources_ が保持, ここは参照解除のみ
    resources_.Shutdown();
    device_.Shutdown();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (comInitialized_) {
        CoUninitialize();
        comInitialized_ = false;
    }
}
