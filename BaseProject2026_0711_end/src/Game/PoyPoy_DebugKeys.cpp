//---------------------------------------------------------------------------
//!	@file	PoyPoy_DebugKeys.cpp
//! @brief	試合中に使う開発用のキー
//---------------------------------------------------------------------------
#include "PoyPoy_DebugKeys.h"
#include "PoyPoy_BigRock.h"
#include "PoyPoy_Bomb.h"
#include "PoyPoy_Crate.h"
#include "PoyPoy_Crystal.h"
#include "PoyPoy_Rock.h"
#include "PoyPoy_SmallCrystal.h"
#include "PoyPoy_UIDraw.h"
#include "Component/ComponentPickUp.h"
#include "Component/ComponentPsycho.h"
#include "Component/ComponentThrowable.h"
#include <format>

namespace PoyPoy {
namespace {
//! 必殺技を放つキー(PsychoType と同じ並び)
constexpr int PSYCHO_KEYS[] = {KEY_INPUT_1, KEY_INPUT_2, KEY_INPUT_3, KEY_INPUT_4};
static_assert(std::size(PSYCHO_KEYS) == static_cast<size_t>(PsychoType::Max));

constexpr int   ITEM_KEY    = KEY_INPUT_5;    //!< 物を取り出すキー
constexpr float ITEM_HEIGHT = 30.0f;          //!< 取り出した物を作る高さ(足元から)
constexpr float TEXT_X      = 12.0f;          //!< 説明の左端
constexpr float TEXT_Y      = 60.0f;          //!< 説明の上端
constexpr float TEXT_LINE   = 20.0f;          //!< 説明の行の間隔
constexpr float TEXT_SIZE   = 16.0f;          //!< 説明の文字の大きさ

//! 取り出せる物
struct ItemKind
{
    const char*  name;           //!< 表示名
    ThrowablePtr (*create)();    //!< 作る関数
};

template<class T>
ThrowablePtr CreateItem()
{
    return Scene::Object::Create<T>();
}

constexpr ItemKind ITEM_KINDS[] = {
    {"ROCK", &CreateItem<Rock>},
    {"BIG ROCK", &CreateItem<BigRock>},
    {"CRATE", &CreateItem<Crate>},
    {"CRYSTAL", &CreateItem<Crystal>},
    {"SMALL CRYSTAL", &CreateItem<SmallCrystal>},
    {"BOMB", &CreateItem<Bomb>},
    {"SMALL BOMB", &CreateItem<SmallBomb>},
    {"TIME BOMB", &CreateItem<TimeBomb>},
};
}    // namespace

void DebugKeys::TakeItem()
{
    auto player  = player_.lock();
    auto pick_up = player->GetComponent<ComponentPickUp>();

    // 前に取り出した物を持ったままなら、場に散らからないように消す
    auto       held = pick_up->GetHeld();
    auto       old  = item_.lock();
    const bool mine = held && old && held->GetOwner() == old.get();
    pick_up->DropHeld();
    if(mine)
        Scene::Object::Release(old);

    auto item = ITEM_KINDS[kind_].create();
    item->SetTranslate(player->GetWorldMatrix().translate() + float3(0.0f, ITEM_HEIGHT, 0.0f));
    pick_up->ExecutePickUp(item->GetComponent<ComponentThrowable>());
    item_ = item;
}

void DebugKeys::Update()
{
    Super::Update();

    auto player  = player_.lock();
    auto pick_up = player ? player->GetComponent<ComponentPickUp>() : nullptr;
    auto psycho  = player ? player->GetComponent<ComponentPsycho>() : nullptr;
    if(!pick_up || !psycho || !player->IsTargetable() || !pick_up->GetStatus(Component::StatusBit::Enable))
        return;    // 倒れている間と、試合の開始前や終了後は使えない

    if(Input::IsKeyDown(ITEM_KEY)) {
        if(pick_up->GetHeld())
            kind_ = (kind_ + 1) % std::size(ITEM_KINDS);
        TakeItem();
    }

    for(size_t i = 0; i < std::size(PSYCHO_KEYS); ++i) {
        if(!Input::IsKeyDown(PSYCHO_KEYS[i]))
            continue;
        if(!pick_up->GetHeld())
            TakeItem();
        psycho->SetType(static_cast<PsychoType>(i));
        psycho->Recover(psycho->GetMaxEnergy());
        pick_up->StartPsychoAim(PSYCHO_KEYS[i]);
        break;
    }
}

void DebugKeys::LateDraw()
{
    Super::LateDraw();

    const u32 color = GetColor(255, 255, 255);
    float     y     = TEXT_Y;
    for(size_t i = 0; i < std::size(PSYCHO_KEYS); ++i, y += TEXT_LINE)
        UIDraw::Text(TEXT_X, y, TEXT_SIZE, color, std::format("{}: {}", i + 1, ComponentPsycho::GetTypeName(static_cast<PsychoType>(i))));
    UIDraw::Text(TEXT_X, y, TEXT_SIZE, color, std::format("{}: ITEM ({})", std::size(PSYCHO_KEYS) + 1, ITEM_KINDS[kind_].name));
}
}    // namespace PoyPoy
