//---------------------------------------------------------------------------
//!	@file	PoyPoy_Loading.cpp
//! @brief	試合前のロード画面
//---------------------------------------------------------------------------
#include "PoyPoy_Loading.h"
#include "InGame.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_Params.h"
#include "PoyPoy_Player.h"
#include "PoyPoy_UIDraw.h"
#include <System/Component/ComponentCamera.h>
#include <System/Component/ComponentModel.h>
#include <System/Graphics/FbxSceneFile.h>
#include <System/Graphics/Model.h>
#include <System/Graphics/NativeModelRegistry.h>
#include <System/Graphics/NativeTextureCache.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <vector>

namespace PoyPoy {
namespace {
const Param MIN_TIME("Loading", "MinTime", 0.8f);    //!< ロード画面を出しておく最短の時間(秒。一瞬だけ映るちらつきを防ぐ)

constexpr float BAR_SPEED = 8.0f;      //!< ゲージが実際の進み具合に追いつく速さ(毎秒の割合)
constexpr float BAR_FULL  = 0.99f;     //!< ゲージが端まで届いたとみなす長さ
constexpr float BAR_W     = 640.0f;    //!< ゲージの幅
constexpr float BAR_H     = 18.0f;     //!< ゲージの高さ
constexpr float BAR_Y     = 400.0f;    //!< ゲージの上端
constexpr float CENTER_X  = 640.0f;    //!< 画面の中央
constexpr float CIRCLE_Y  = 360.0f;    //!< 後ろの魔法陣の中心の高さ
constexpr float CIRCLE_R  = 270.0f;    //!< 後ろの魔法陣の半径
constexpr float DOT_X     = 858.0f;    //!< 文字の後ろの点の左端
constexpr float DOT_SPEED = 3.0f;      //!< 文字の後ろの点が増える速さ(1秒あたりの数)

//! 試合に出る物のモデルを置くフォルダ(ここに置いたモデルは、自動で全部先に読む)
constexpr const char* ITEM_FOLDERS[] = {
    "data/Game/Models/Object",
    "data/Game/Models/Items",
    "data/Game/Models/Primitive",
};

bool g_all_loaded = false;    //!< 全部読み終わったことがあるか(読んだ物はエンジンが残すので、次からは読まない)

//! @brief フォルダの中のモデルを探して追加する
//! @param folder フォルダのパス
//! @param models [out] 追加先
void AddModels(const char* folder, std::vector<std::string>& models)
{
    // 同じ名前で形式違いのファイルがあるときは、ゲームが指定する形式(mv1、xの順)を選ぶ。
    // FBXしかない物も、ゲームからは .mv1 の名前で指定する
    std::map<std::string, std::string> found;    // 拡張子を除いたパス → 拡張子
    std::error_code                    error;
    for(const auto& file : std::filesystem::directory_iterator(folder, error)) {
        const std::string type = file.path().extension().string();
        const std::string name = std::filesystem::path(file.path()).replace_extension().generic_string();
        const bool        mv1  = std::filesystem::exists(name + ".mv1", error);
        const bool        x    = std::filesystem::exists(name + ".x", error);
        if(type == ".mv1" || type == ".x" || type == ".fbx")
            found[name] = !mv1 && x ? ".x" : ".mv1";
    }
    for(const auto& [name, type] : found) models.push_back(name + type);
}

//! @brief 先に読むモデルの一覧の取得(先頭はプレイヤー)
const std::vector<std::string>& GetModels()
{
    static const std::vector<std::string> models = [] {
        std::vector<std::string> list = {Player::MODEL_PATH, Ground::MODEL_PATH};
        for(const char* folder : ITEM_FOLDERS) AddModels(folder, list);
        return list;
    }();
    return models;
}

//! @brief 裏で処理中の物の数の取得
u32 CountPending()
{
    u32 count = NativeTextureCache::PendingPrefetches() + FbxSceneFile::PendingPrefetches();
    for(const auto& path : GetModels()) count += Model::isPreloaded(path) ? 0 : 1;
    return count;
}

//! @brief モデルに対応するFBXの解析を裏で始める(FBXがなければ何もしない)
void PrefetchFbx(const std::string& model_path, FbxSceneFile::Purpose purpose)
{
    std::error_code error;
    const auto      fbx = std::filesystem::path(model_path).replace_extension(".fbx");
    if(std::filesystem::exists(fbx, error))
        FbxSceneFile::Prefetch(fbx.generic_string(), purpose);
}

//! @brief モデルに付いている画像(同じ名前の .fbm フォルダの中)の展開を裏で始める
void PrefetchImages(const std::string& model_path)
{
    std::error_code error;
    const auto      folder = std::filesystem::path(model_path).replace_extension(".fbm");
    for(const auto& file : std::filesystem::directory_iterator(folder, error)) {
        if(file.is_regular_file(error))
            NativeTextureCache::Prefetch(file.path().generic_string());
    }
}

//! @brief モデルを1つ読む(読んだ中身はエンジンが残すので、ここではすぐ手放す)
//! @param index GetModels() の番号
void LoadModel(size_t index)
{
    auto model = std::make_shared<ComponentModel>();
    model->Load(GetModels()[index]);
    if(index == 0)
        model->SetAnimation(Player::GetAnimations());
}
}    // namespace

//! @brief 初期化
//! @return 初期化済み
bool PoyPoy_Loading::Init()
{
    Params::Update();

    loaded_   = g_all_loaded ? GetModels().size() : 0;
    time_     = 0.0f;
    bar_      = 0.0f;
    drawn_    = false;
    changing_ = false;

    Scene::Object::Create<Object>("Camera")->AddComponent<ComponentCamera>()->SetPositionAndTarget({0, 20, -50}, {0, 10, 0});

    // モデル本体(DxLib)。ファイルがない物は、FBXだけで描くモデル
    for(const auto& path : GetModels()) {
        std::error_code error;
        if(std::filesystem::exists(path, error))
            Model::preload(path);
    }

    // 画像とFBX。DxLibの描画を使う設定のときは、どちらも使わない
    if(!g_all_loaded && NativeModelRegistry::Enabled()) {
        for(size_t i = 0; i < GetModels().size(); ++i) {
            PrefetchImages(GetModels()[i]);
            PrefetchFbx(GetModels()[i], FbxSceneFile::Purpose::Material);
            if(i > 0)
                PrefetchFbx(GetModels()[i], FbxSceneFile::Purpose::Mesh);
        }
        PrefetchFbx(Player::MODEL_PATH, FbxSceneFile::Purpose::Skinned);
        for(const auto& animation : Player::GetAnimations()) PrefetchFbx(animation.file_path_, FbxSceneFile::Purpose::Skinned);
    }
    tasks_ = CountPending();
    return true;
}

//! @brief 更新(裏の処理を待ってから、モデルを1フレームに1つ読む)
void PoyPoy_Loading::Update()
{
    // 何も映らないまま重い処理を始めないよう、先に1回描く
    if(!drawn_ || changing_)
        return;

    const float dt = GetDeltaTime();
    time_ += dt;
    bar_  += (GetProgress() - bar_) * (std::min)(BAR_SPEED * dt, 1.0f);

    if(CountPending() > 0)
        return;

    if(loaded_ < GetModels().size()) {
        LoadModel(loaded_);
        ++loaded_;
        g_all_loaded = loaded_ == GetModels().size();
        return;
    }

    if(time_ >= MIN_TIME && bar_ >= BAR_FULL) {
        changing_ = true;
        Scene::Change(Scene::GetScene<InGame>());
    }
}

//! @brief 読み込みの進み具合の取得
float PoyPoy_Loading::GetProgress() const
{
    const u32 finished = tasks_ - (std::min)(CountPending(), tasks_);
    return static_cast<float>(loaded_ + finished) / static_cast<float>(GetModels().size() + tasks_);
}

void PoyPoy_Loading::LateDraw()
{
    const u32 white = GetColor(255, 255, 255);
    UIDraw::Backdrop();
    UIDraw::MagicCircle(CENTER_X, CIRCLE_Y, CIRCLE_R, GetColor(200, 160, 255), 0.5f);

    // 点の数で文字がずれないよう、点は別に描く
    UIDraw::TextCenterShadow(CENTER_X, 320.0f, 48.0f, GetColor(255, 224, 150), "NOW LOADING");
    UIDraw::Text(DOT_X, 320.0f, 48.0f, white, std::string(static_cast<size_t>(time_ * DOT_SPEED) % 4, '.'));
    UIDraw::Bar(CENTER_X - BAR_W * 0.5f, BAR_Y, BAR_W, BAR_H, bar_, GetColor(255, 200, 40), GetColor(48, 34, 96));
    drawn_ = true;
}

//! @brief 終了(途中で抜けたときに、裏の処理を残さない)
void PoyPoy_Loading::Exit()
{
    NativeTextureCache::DiscardPrefetches();
    FbxSceneFile::DiscardPrefetches();
}

}    // namespace PoyPoy
