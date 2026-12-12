// Engine.h : ウィンドウ・ゲームループ・レンダリング基盤の統合
#pragma once

#include <windows.h>
#include <string>

#include "Core/Types.h"
#include "Core/Math.h"
#include "Graphics/GraphicsDevice.h"
#include "Graphics/Shader.h"
#include "Graphics/Mesh.h"
#include "Graphics/Camera.h"
#include "Graphics/Renderer.h"
#include "Graphics/Scene.h"
#include "Graphics/Model.h"
#include "Resources/ResourceManager.h"

class Engine {
public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    bool Initialize(HINSTANCE instance, s32 cmdShow);
    s32 Run();
    bool SmokeTest(HINSTANCE instance);   // 1フレーム描画までを検証し即終了 (CI 用)

private:
    struct Vertex {
        Math::Float3 position;
        Math::Float3 color;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void OnResize(u32 width, u32 height);
    void Update(f32 dt);
    void Render();
    void Shutdown();

    bool InitializeResources();
    bool InitializeComAndTextures();
    bool InitializeModelResources();
    std::string GenerateProbeObjIfMissing();
    std::string GenerateProbeTextureIfMissing();
    bool VerifyHierarchyWithGltf();   // 階層TRSを検証(自動生成 glTF+bin を読込)
    bool VerifySceneHierarchy();      // シーン階層のワールド合成を検証
    bool VerifyTextureUV();           // テクスチャUVが [0,1] を張ることを検証

    HINSTANCE instance_ = nullptr;
    HWND      hwnd_     = nullptr;

    GraphicsDevice device_;
    ResourceManager resources_;
    Shader         shader_;
    Mesh           mesh_;
    Camera         camera_;
    Renderer       renderer_;

    Shader         modelShader_;
    Model*         loadedModel_ = nullptr;
    Scene          scene_;
    bool           comInitialized_ = false;

    f32 orbitAngle_ = 0.0f;
};
