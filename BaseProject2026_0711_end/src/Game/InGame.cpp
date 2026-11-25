//---------------------------------------------------------------------------
//!	@file	InGame.cpp
//! @brief	InGame
//---------------------------------------------------------------------------
#include "InGame.h"
#include "PoyPoy_GameOver.h"

#include "PoyPoy_Player.h"
#include "PoyPoy_Dummy.h"
#include "PoyPoy_NPC.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_Camera.h"
#include "PoyPoy_ThrowableObject.h"
#include "PoyPoy_UI.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_Spawner.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_Crate.h"

namespace PoyPoy {

//! @brief 初期化
//! @return 初期化済み
bool InGame::Init()
{
    // 最初に1回動作する
    // ただし trueを返さなければ Initに何回も来る仕様。

    Scene::Object::Create<Ground>();

    Scene::Object::Create<Player>()->SetTranslate(float3(0, 5.0f, 0));

    // 移動機能を持たないダミーのプレイヤー
    Scene::Object::Create<Dummy>();

    // プレイヤー扱いで勝手に歩き回るNPC(自動追尾カメラのテスト対象も兼ねる)
    Scene::Object::Create<NPC>()->SetTranslate(float3(-20.0f, 5.0f, 10.0f));
    Scene::Object::Create<NPC>()->SetTranslate(float3(25.0f, 5.0f, -15.0f));
    Scene::Object::Create<NPC>()->SetTranslate(float3(-10.0f, 5.0f, -35.0f));

    // 拾って投げると導火線で爆発する爆弾(近接範囲ダメージ)
    Scene::Object::Create<Bomb>()->SetTranslate(float3(8.0f, 5.0f, 0));

    // 小さい爆弾(爆風が小さく軽い。爆風がボムに当たると誘爆する)
    Scene::Object::Create<SmallBomb>()->SetTranslate(float3(12.0f, 3.0f, 0));

    // 岩石の投げ物(スフィアコリジョン・重くて転がらない)
    Scene::Object::Create<Rock>()->SetTranslate(float3(16.0f, 5.0f, 0));

    // 投げると当たった瞬間に壊れて中身のバフ・デバフアイテムが出てくる木箱
    Scene::Object::Create<Crate>()->SetTranslate(float3(20.0f, 5.0f, 0));

    // バフ・デバフアイテムは箱からしか入手できないためここでは配置しない

    Scene::Object::Create<Camera>();

    Scene::Object::Create<Crystal>()->SetTranslate(float3(0, 50.0f, 0));

    // 飛び回って投げ物のプールを常に15個保つスポーン源(壊れたぶん次を生成する)
    Scene::Object::Create<Spawner>()->SetTranslate(float3(0, 25.0f, 0));

    // ゲーム画面にUIを表示する
    Scene::Object::Create<PoyPoy_UI>();

    return true;
}

void InGame::Update()
{
}

}    // namespace PoyPoy
