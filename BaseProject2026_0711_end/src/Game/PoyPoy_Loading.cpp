//---------------------------------------------------------------------------
//!	@file	PoyPoy_Loading.cpp
//! @brief	試合で使うモデルの先読み
//---------------------------------------------------------------------------
#include "PoyPoy_Loading.h"
#include "PoyPoy_Ground.h"
#include "PoyPoy_Player.h"
#include <System/Component/ComponentModel.h>
#include <System/Graphics/FbxSceneFile.h>
#include <System/Graphics/Model.h>
#include <System/Graphics/NativeModelRegistry.h>
#include <System/Graphics/NativeTextureCache.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <vector>

namespace PoyPoy::Loading {
namespace {
//! 試合に出る物のモデルを置くフォルダ(ここに置いたモデルは、自動で全部先に読む)
constexpr const char* ITEM_FOLDERS[] = {
    "data/Game/Models/Object",
    "data/Game/Models/Items",
    "data/Game/Models/Primitive",
};

bool g_all_loaded = false;    //!< 全部読み終わったことがあるか(読んだ物はエンジンが残すので、次からは読まない)
size_t g_loaded = 0;            //!< 読み終わったモデルの数
u32    g_tasks  = 0;            //!< 裏で処理する物(モデル、画像、FBX)の数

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

void Start()
{
    g_loaded = g_all_loaded ? GetModels().size() : 0;
    g_tasks  = 0;
    if(g_all_loaded)
        return;

    // モデル本体(DxLib)。ファイルがない物は、FBXだけで描くモデル
    for(const auto& path : GetModels()) {
        std::error_code error;
        if(std::filesystem::exists(path, error))
            Model::preload(path);
    }

    // 画像とFBX。DxLibの描画を使う設定のときは、どちらも使わない
    if(NativeModelRegistry::Enabled()) {
        for(size_t i = 0; i < GetModels().size(); ++i) {
            PrefetchImages(GetModels()[i]);
            PrefetchFbx(GetModels()[i], FbxSceneFile::Purpose::Material);
            if(i > 0)
                PrefetchFbx(GetModels()[i], FbxSceneFile::Purpose::Mesh);
        }
        PrefetchFbx(Player::MODEL_PATH, FbxSceneFile::Purpose::Skinned);
        for(const auto& animation : Player::GetAnimations()) PrefetchFbx(animation.file_path_, FbxSceneFile::Purpose::Skinned);
    }
    g_tasks = CountPending();
}

bool Update()
{
    if(g_all_loaded)
        return true;

    // 裏の処理を待ってから、モデルを1フレームに1つ読む
    if(CountPending() > 0)
        return false;

    LoadModel(g_loaded);
    ++g_loaded;
    g_all_loaded = g_loaded == GetModels().size();
    return g_all_loaded;
}

float GetProgress()
{
    const u32 finished = g_all_loaded ? g_tasks : g_tasks - (std::min)(CountPending(), g_tasks);
    return static_cast<float>(g_loaded + finished) / static_cast<float>(GetModels().size() + g_tasks);
}

void Finish()
{
    NativeTextureCache::DiscardPrefetches();
    FbxSceneFile::DiscardPrefetches();
}

}    // namespace PoyPoy::Loading
