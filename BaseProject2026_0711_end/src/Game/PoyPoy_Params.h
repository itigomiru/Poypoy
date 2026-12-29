//---------------------------------------------------------------------------
//!	@file	PoyPoy_Params.h
//! @brief	外部ファイル(data/Game/Params.ini)で調整できる数値
//---------------------------------------------------------------------------
#pragma once
#include <cfloat>
#include <string>

//! @brief 調整用の数値の読み込み。ゲーム中にファイルを保存すると読み直す。
//!        ファイルや項目がないときは、コードに書いた既定値で動く
namespace PoyPoy::Params {

//! @brief ファイルが保存されていたら読み直す(毎フレーム呼ぶ。最初の1回は必ず読む)
void Update();

//! @brief 数値の取得(生成時に1回読む値用。毎フレーム使う値は Param で宣言する)
//! @param section セクション名
//! @param key     項目名
//! @param def     ファイルにないときの値
//! @param min,max 使える範囲(外れた値は範囲内に収める)
float Get(const std::string& section, const std::string& key, float def, float min = -FLT_MAX, float max = FLT_MAX);

//! @brief 読み込んだ回数の取得(値をまとめて作り直すかどうかの判断用)
u32 GetRevision();

//! @brief 画面に出すお知らせの取得(読み直した直後と、書き間違いがある間だけ。ほかは空文字)
std::string GetNotice();

}    // namespace PoyPoy::Params

namespace PoyPoy {

//! @brief ファイルから読む数値1つ。定数の代わりに宣言して、float と同じように使う(読み直すと値が変わる)
class Param
{
public:
    //! @param section,key 名前(文字列リテラルを渡すこと)
    //! @param def         ファイルにないときの値
    //! @param min,max     使える範囲
    Param(const char* section, const char* key, float def, float min = 0.0f, float max = FLT_MAX);

    Param(const Param&)            = delete;
    Param& operator=(const Param&) = delete;

    //! @brief 今の値の取得
    float Get() const { return value_; }
    operator float() const { return value_; }

    //! @brief 読み込んだ内容から値を取り直す
    void Refresh();

private:
    const char* section_;    //!< セクション名
    const char* key_;        //!< 項目名
    float       def_;        //!< 既定値
    float       min_;        //!< 下限
    float       max_;        //!< 上限
    float       value_;      //!< 今の値
};
}    // namespace PoyPoy
