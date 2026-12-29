//---------------------------------------------------------------------------
//!	@file	PoyPoy_Params.cpp
//! @brief	外部ファイル(data/Game/Params.ini)で調整できる数値
//---------------------------------------------------------------------------
#include "PoyPoy_Params.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace PoyPoy {
namespace {
using Clock = std::chrono::steady_clock;

constexpr const char* FILE_PATH = "data/Game/Params.ini";    //!< 調整用ファイル

constexpr std::chrono::milliseconds CHECK_INTERVAL{500};     //!< ファイルの保存を確かめる間隔
constexpr std::chrono::milliseconds NOTICE_TIME{2500};       //!< 読み直したお知らせを出す時間

std::unordered_map<std::string, float> g_values;              //!< 読み込んだ値(名前は "セクション/項目" の小文字)
std::filesystem::file_time_type        g_file_time{};         //!< 読み込んだファイルの保存日時
Clock::time_point                      g_next_check{};        //!< 次にファイルを確かめる時刻
Clock::time_point                      g_notice_end{};        //!< お知らせを消す時刻
u32                                    g_revision   = 0;      //!< 読み込んだ回数
int                                    g_error_line = 0;      //!< 書き間違いのある最初の行(0はなし)

//! @brief Param の一覧(静的変数の初期化順に左右されないよう、関数の中に置く)
std::vector<Param*>& Registry()
{
    static std::vector<Param*> list;
    return list;
}

//! @brief 前後の空白を取り除く
std::string Trim(const std::string& text)
{
    const char* spaces = " \t\r\n";
    const auto  begin  = text.find_first_not_of(spaces);
    if(begin == std::string::npos)
        return "";
    return text.substr(begin, text.find_last_not_of(spaces) - begin + 1);
}

//! @brief 値を探すための名前を作る(大文字と小文字は区別しない)
std::string MakeName(const std::string& section, const std::string& key)
{
    std::string name = section + "/" + key;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

//! @brief ファイルを読む
//! @return 読めたならtrue(開けなければ今の値のまま)
bool Load()
{
    std::ifstream file(FILE_PATH);
    if(!file)
        return false;

    std::unordered_map<std::string, float> values;
    std::string                            section;
    std::string                            line;
    int                                    error_line = 0;
    for(int number = 1; std::getline(file, line); ++number) {
        if(number == 1 && line.starts_with("\xEF\xBB\xBF"))
            line.erase(0, 3);

        line = Trim(line.substr(0, line.find(';')));    // ; から後ろは説明
        if(line.empty())
            continue;

        if(line.front() == '[' && line.back() == ']') {
            section = Trim(line.substr(1, line.size() - 2));
            continue;
        }

        const auto  equal = line.find('=');
        const auto  text  = equal == std::string::npos ? std::string() : Trim(line.substr(equal + 1));
        float       value = 0.0f;
        const auto  end   = text.data() + text.size();
        const auto  parse = std::from_chars(text.data(), end, value);
        if(text.empty() || parse.ec != std::errc() || parse.ptr != end || !std::isfinite(value)) {
            if(error_line == 0)
                error_line = number;
            continue;
        }
        values[MakeName(section, Trim(line.substr(0, equal)))] = value;
    }

    g_values     = std::move(values);
    g_error_line = error_line;
    return true;
}
}    // namespace

//---------------------------------------------------------------------------
// Params
//---------------------------------------------------------------------------
void Params::Update()
{
    const auto now = Clock::now();
    if(now < g_next_check)
        return;
    g_next_check = now + CHECK_INTERVAL;

    std::error_code error;
    const auto      time = std::filesystem::last_write_time(FILE_PATH, error);
    if(error || time == g_file_time || !Load())
        return;

    g_file_time = time;
    for(auto* param : Registry()) param->Refresh();
    if(++g_revision > 1)
        g_notice_end = now + NOTICE_TIME;
}

float Params::Get(const std::string& section, const std::string& key, float def, float min, float max)
{
    const auto it = g_values.find(MakeName(section, key));
    return std::clamp(it != g_values.end() ? it->second : def, min, max);
}

u32 Params::GetRevision()
{
    return g_revision;
}

std::string Params::GetNotice()
{
    if(g_error_line > 0)
        return std::format("Params.ini ERROR: line {}", g_error_line);
    return Clock::now() < g_notice_end ? "Params.ini reloaded" : "";
}

//---------------------------------------------------------------------------
// Param
//---------------------------------------------------------------------------
Param::Param(const char* section, const char* key, float def, float min, float max)
    : section_(section)
    , key_(key)
    , def_(def)
    , min_(min)
    , max_(max)
    , value_(def)
{
    Registry().push_back(this);
}

void Param::Refresh()
{
    value_ = Params::Get(section_, key_, def_, min_, max_);
}
}    // namespace PoyPoy
