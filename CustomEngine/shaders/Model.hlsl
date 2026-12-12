// Model.hlsl : ベース色 + albedo テクスチャ + 簡易ディレクショナルライト (Phase 2)
// 法線マップ/発光/複数マテリアルパスは後続 Phase で拡張

cbuffer PerFrame : register(b0) {
    float4x4 ViewProj;
    float4x4 Model;         // インスタンス/ノードのワールド変換(行ベクトル: v * M)
    float3   lightDir;      // 表面->光源を向く方向(正規化)
    float    _pad0;
    float4   baseColor;     // RGB=色, A=opacity
};

Texture2D    albedoTex     : register(t0);
SamplerState albedoSampler : register(s0);

struct VSInput {
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 texCoord : TEXCOORD0;
};

struct VSOutput {
    float4 position : SV_POSITION;
    float3 normal   : NORMAL0;
    float2 texCoord : TEXCOORD0;
};

VSOutput VSMain(VSInput input) {
    VSOutput output;
    float4 worldPos = mul(float4(input.position, 1.0f), Model);
    output.position = mul(worldPos, ViewProj);
    output.normal   = mul(input.normal, (float3x3)Model);
    output.texCoord = input.texCoord;
    return output;
}

float4 PSMain(VSOutput input) : SV_TARGET {
    float3 n = normalize(input.normal);
    float diffuse = saturate(dot(n, lightDir));
    float4 albedo = albedoTex.Sample(albedoSampler, input.texCoord);
    float3 color = baseColor.rgb * albedo.rgb * (0.35f + 0.65f * diffuse);
    return float4(color, baseColor.a * albedo.a);
}
