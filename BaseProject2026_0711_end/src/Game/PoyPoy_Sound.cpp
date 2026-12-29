//---------------------------------------------------------------------------
//!	@file	PoyPoy_Sound.cpp
//! @brief	効果音とBGM
//---------------------------------------------------------------------------
#include "PoyPoy_Sound.h"
#include "PoyPoy_Params.h"
#include <array>
#include <filesystem>
#include <string>

namespace PoyPoy::Sound {
namespace {
const Param SE_VOLUME("Sound", "SEVolume", 0.8f, 0.0f, 1.0f);      //!< 効果音の大きさ
const Param BGM_VOLUME("Sound", "BGMVolume", 0.5f, 0.0f, 1.0f);    //!< BGMの大きさ

constexpr const char* FOLDER       = "data/Game/Sounds/";            //!< 音を置くフォルダ
constexpr const char* EXTENSIONS[] = {".wav", ".ogg", ".mp3"};    //!< 使える形式

//! ファイル名(拡張子なし。並びは SE、BGM と同じ)
constexpr const char* SE_NAMES[]  = {"cursor", "decide", "count", "go", "pickup", "throw", "just", "psycho", "hit", "ko", "blast", "break",
                                       "dodge", "bounce", "land", "charge", "spawn", "meteor", "item", "warning", "ready", "finish", "transition"};
constexpr const char* BGM_NAMES[] = {"bgm_menu", "bgm_battle", "bgm_result"};
static_assert(std::size(SE_NAMES) == static_cast<size_t>(SE::Max));
static_assert(std::size(BGM_NAMES) == static_cast<size_t>(BGM::Max));

constexpr int NO_SOUND   = -1;     //!< ファイルがない音のハンドル
constexpr int REPEAT_WAIT = 50;    //!< 同じ音を続けて鳴らすときに空ける時間(ミリ秒。重なって大きくなりすぎないように)
constexpr int MAX_VOLUME = 255;    //!< DxLibの音量の最大値

int g_bgm = NO_SOUND;    //!< 今流しているBGMのハンドル

//! @brief 音を1つ読む
int Load(const char* name)
{
    std::error_code error;
    for(const char* extension : EXTENSIONS) {
        const std::string path = std::string(FOLDER) + name + extension;
        if(std::filesystem::exists(path, error))
            return LoadSoundMem(path.c_str());
    }
    return NO_SOUND;
}

//! @brief 名前の一覧をまとめて読む
template <size_t N>
std::array<int, N> LoadAll(const char* const (&names)[N])
{
    std::array<int, N> handles{};
    for(size_t i = 0; i < N; ++i) handles[i] = Load(names[i]);
    return handles;
}
}    // namespace

void Play(SE se)
{
    // 最初に使うとき(タイトル画面)に全部読むので、試合中に読み込みで止まらない
    static const auto handles = LoadAll(SE_NAMES);
    const int         handle  = handles[static_cast<size_t>(se)];
    if(handle == NO_SOUND)
        return;

    static std::array<int, static_cast<size_t>(SE::Max)> last{};    // 前に鳴らした時刻
    int&                                                 before = last[static_cast<size_t>(se)];
    const int                                            now    = GetNowCount();
    if(before != 0 && now - before < REPEAT_WAIT)
        return;
    before = now;
    ChangeVolumeSoundMem(static_cast<int>(MAX_VOLUME * SE_VOLUME), handle);
    PlaySoundMem(handle, DX_PLAYTYPE_BACK);
}

void PlayBgm(BGM bgm)
{
    static const auto handles = LoadAll(BGM_NAMES);
    const int         handle  = handles[static_cast<size_t>(bgm)];
    if(handle != g_bgm) {
        StopBgm();
        g_bgm = handle;
        if(handle != NO_SOUND)
            PlaySoundMem(handle, DX_PLAYTYPE_LOOP);
    }
    if(handle != NO_SOUND)
        ChangeVolumeSoundMem(static_cast<int>(MAX_VOLUME * BGM_VOLUME), handle);
}

void StopBgm()
{
    if(g_bgm != NO_SOUND)
        StopSoundMem(g_bgm);
    g_bgm = NO_SOUND;
}

}    // namespace PoyPoy::Sound
