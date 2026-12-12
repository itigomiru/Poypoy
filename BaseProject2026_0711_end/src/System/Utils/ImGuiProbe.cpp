//---------------------------------------------------------------------------
//! Dear ImGui offscreen render smoke probe (Stage 4 font->ImGui groundwork).
//! Creates a DX11 device + an offscreen RGBA8 target, inits the ImGui DX11
//! backend (input-free), renders a filled rect (and default-font text) into it,
//! then reads back and verifies the rect region is the drawn color while the
//! background stays dark. Validates ImGui's DX11 draw path headlessly.
//! Does not touch the live game loop. Run with --imgui-probe. ASCII comments.
//---------------------------------------------------------------------------
#include "imgui.h"
#include "backends/imgui_impl_dx11.h"

#include <d3d11.h>
#include <fstream>
#include <string>

void RunImGuiProbe()
{
    std::ofstream f("imgui_probe_status.txt");
    auto log = [&](const std::string& s) { f << s << "\n"; };

    log("imgui probe begin");

    const int W = 200, H = 80;

    ID3D11Device*         device = nullptr;
    ID3D11DeviceContext*  ctx    = nullptr;
    ID3D11Texture2D*      rt     = nullptr;
    ID3D11RenderTargetView* rtv  = nullptr;
    ID3D11Texture2D*      st     = nullptr;

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, nullptr, &ctx);
    if(FAILED(hr)) { log("D3D11CreateDevice failed"); return; }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = W;
    td.Height = H;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    hr = device->CreateTexture2D(&td, nullptr, &rt);
    if(FAILED(hr)) { log("RT create failed"); goto cleanup; }

    hr = device->CreateRenderTargetView(rt, nullptr, &rtv);
    if(FAILED(hr)) { log("RTV create failed"); goto cleanup; }

    {
        D3D11_TEXTURE2D_DESC sd = td;
        sd.BindFlags = 0;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if(FAILED(device->CreateTexture2D(&sd, nullptr, &st))) { log("staging failed"); goto cleanup; }
    }

    {
        ImGui::CreateContext();
        ImGui::StyleColorsDark();

        if(!ImGui_ImplDX11_Init(device, ctx)) {
            log("ImGui_ImplDX11_Init FAILED");
            ImGui::DestroyContext();
            goto cleanup;
        }

        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2((float)W, (float)H);

        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        dl->AddRectFilled(ImVec2(50.0f, 20.0f), ImVec2(150.0f, 60.0f), ImColor(255, 0, 0));
        dl->AddText(ImVec2(60.0f, 30.0f), ImColor(255, 255, 0), "IMGUI");

        ImGui::Render();
        ImDrawData* dd = ImGui::GetDrawData();

        const float bg[4] = {0.06f, 0.06f, 0.06f, 1.0f};
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->ClearRenderTargetView(rtv, bg);
        if(dd != nullptr && dd->CmdListsCount > 0) {
            ImGui_ImplDX11_RenderDrawData(dd);
        }

        ctx->CopyResource(st, rt);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        int rr = 0, gg = 0, bb = 0;
        int or_ = 0, og = 0, ob = 0;
        bool readOK = false;
        if(SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &mapped))) {
            const unsigned char* pRect = (const unsigned char*)mapped.pData + (size_t)40 * mapped.RowPitch + 100 * 4;
            const unsigned char* pOut  = (const unsigned char*)mapped.pData + (size_t)5  * mapped.RowPitch + 5   * 4;
            rr = pRect[0]; gg = pRect[1]; bb = pRect[2];
            or_ = pOut[0]; og = pOut[1]; ob = pOut[2];
            readOK = true;
            ctx->Unmap(st, 0);
        }

        bool rectOK = readOK && (rr > 150 && gg < 90 && bb < 90);
        bool bgOK   = readOK && (or_ < 60 && og < 60 && ob < 60);

        log("cmdListsCount=" + std::to_string(dd != nullptr ? (int)dd->CmdListsCount : -1));
        log("rect_px=" + std::to_string(rr) + "," + std::to_string(gg) + "," + std::to_string(bb) + " rectOK=" + (rectOK ? "YES" : "NO"));
        log("bg_px=" + std::to_string(or_) + "," + std::to_string(og) + "," + std::to_string(ob) + " bgOK=" + (bgOK ? "YES" : "NO"));
        log(std::string("IMGUI_RENDER ") + ((rectOK && bgOK) ? "PASS" : "FAIL"));

        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext();
    }

cleanup:
    if(rtv)    rtv->Release();
    if(rt)     rt->Release();
    if(st)     st->Release();
    if(ctx)    ctx->Release();
    if(device) device->Release();

    log("imgui probe end");
}
