//---------------------------------------------------------------------------
//! @file   InputKey.cpp
//! @brief  キー入力管理
//---------------------------------------------------------------------------
#include "InputKey.h"
#include "InputBackend.h"
#include <System/Scene.h>

// DxLib にも XINPUT_STATE があり名前がぶつかるので、SDK側の名前を変えて読み込む(InputPad.cpp と同じ)
#define XINPUT_STATE KeyXInputState
#include <xinput.h>
#undef XINPUT_STATE
#pragma comment(lib, "xinput.lib")

namespace Input {

namespace {
constexpr int MAX_KEY_NUM = PadKey(PAD_MAX + VIRTUAL_PAD_MAX, PadButton::Up);    //!< キーボードとパッドを合わせたキーIDの数

enum face
{
    Primary,
    Secondary,

    Num,
};

std::array<std::array<char, MAX_KEY_NUM>, face::Num> keys;

int primary = face::Primary;

int key_now()
{
    return primary;
}
int key_old()
{
    return primary == face::Primary ? face::Secondary : face::Primary;
}

std::array<unsigned char, MAX_KEY_NUM> key_count;

constexpr SHORT PAD_STICK_ON   = 12000;    //!< スティックを倒したとみなす量(最大32767。斜めも両方向が入る大きさ)
constexpr DWORD PAD_RETRY_TIME = 1000;     //!< つながっていないパッドを調べ直す間隔(ミリ秒。毎フレーム調べると重い)

constexpr int VIRTUAL_KEY_START = VirtualPadKey(0, PadButton::Up);    //!< 仮想パッドの最初のキーID

std::array<char, MAX_KEY_NUM - VIRTUAL_KEY_START> virtual_keys{};    //!< 次のフレームで押す仮想パッドのボタン

std::array<bool, PAD_MAX>  pad_connected{};     //!< パッドがつながっているか
std::array<DWORD, PAD_MAX> pad_check_time{};    //!< つながっていないと分かった時刻

//! 自分のウィンドウが前面にあるか(ほかのアプリの操作中に反応しないようにする)
bool IsForeground()
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process_id);
    return process_id == GetCurrentProcessId();
}

//! パッドの状態をキーの配列に書き込む
void FillPads(std::array<char, MAX_KEY_NUM>& dst)
{
    std::fill(dst.begin() + KEYBOARD_KEY_NUM, dst.end(), 0);

    const bool  foreground = IsForeground();
    const DWORD now        = GetTickCount();
    for(int pad = 0; pad < PAD_MAX; ++pad) {
        if(!pad_connected[pad] && pad_check_time[pad] != 0 && now - pad_check_time[pad] < PAD_RETRY_TIME)
            continue;

        KeyXInputState state{};
        pad_connected[pad] = XInputGetState(pad, &state) == ERROR_SUCCESS;
        if(!pad_connected[pad]) {
            pad_check_time[pad] = now;
            continue;
        }
        if(!foreground)
            continue;

        const auto& g      = state.Gamepad;
        const auto  set    = [&](PadButton button, bool on) { dst[PadKey(pad, button)] = on ? 1 : 0; };
        const auto  button = [&](WORD mask) { return (g.wButtons & mask) != 0; };
        set(PadButton::Up, g.sThumbLY > PAD_STICK_ON || button(XINPUT_GAMEPAD_DPAD_UP));
        set(PadButton::Down, g.sThumbLY < -PAD_STICK_ON || button(XINPUT_GAMEPAD_DPAD_DOWN));
        set(PadButton::Left, g.sThumbLX < -PAD_STICK_ON || button(XINPUT_GAMEPAD_DPAD_LEFT));
        set(PadButton::Right, g.sThumbLX > PAD_STICK_ON || button(XINPUT_GAMEPAD_DPAD_RIGHT));
        set(PadButton::A, button(XINPUT_GAMEPAD_A));
        set(PadButton::B, button(XINPUT_GAMEPAD_B));
        set(PadButton::X, button(XINPUT_GAMEPAD_X));
        set(PadButton::Y, button(XINPUT_GAMEPAD_Y));
        set(PadButton::LB, button(XINPUT_GAMEPAD_LEFT_SHOULDER));
        set(PadButton::RB, button(XINPUT_GAMEPAD_RIGHT_SHOULDER));
        set(PadButton::Start, button(XINPUT_GAMEPAD_START));
        set(PadButton::Back, button(XINPUT_GAMEPAD_BACK));
    }
}

//! E5-A: DxLib KEY_INPUT_* codes are DirectInput DIK scan codes (DxLib.h:
//! KEY_INPUT_SPACE=0x39, KEY_INPUT_W=0x11, KEY_INPUT_UP=0xC8...), NOT virtual
//! keys. Map every DxLib code the game uses (grep of src) to its VK; unmapped
//! codes stay 0. Same pressed-state polling semantics as GetHitKeyStateAll.
const unsigned char* dik_to_vk()
{
    static unsigned char t[256] = {};
    t[KEY_INPUT_ESCAPE] = VK_ESCAPE;
    t[KEY_INPUT_1]      = '1';    // VK digit/letter codes equal ASCII
    t[KEY_INPUT_2]      = '2';
    t[KEY_INPUT_3]      = '3';
    t[KEY_INPUT_W]      = 'W';
    t[KEY_INPUT_RETURN] = VK_RETURN;
    t[KEY_INPUT_A]      = 'A';
    t[KEY_INPUT_S]      = 'S';
    t[KEY_INPUT_D]      = 'D';
    t[KEY_INPUT_LSHIFT] = VK_LSHIFT;    // VK_SHIFT だと右Shift(2Pの拾うキー)でも反応してしまう
    t[KEY_INPUT_Q]      = 'Q';
    t[KEY_INPUT_E]      = 'E';
    t[KEY_INPUT_F]      = 'F';
    t[KEY_INPUT_B]      = 'B';
    t[KEY_INPUT_M]      = 'M';
    t[KEY_INPUT_RSHIFT]   = VK_RSHIFT;
    t[KEY_INPUT_RCONTROL] = VK_RCONTROL;
    t[KEY_INPUT_COMMA]    = VK_OEM_COMMA;
    t[KEY_INPUT_PERIOD]   = VK_OEM_PERIOD;
    t[KEY_INPUT_SLASH]    = VK_OEM_2;
    t[KEY_INPUT_BACK]     = VK_BACK;
    t[KEY_INPUT_Z]      = 'Z';
    t[KEY_INPUT_C]      = 'C';
    t[KEY_INPUT_LALT]   = VK_MENU;
    t[KEY_INPUT_SPACE]  = VK_SPACE;
    t[KEY_INPUT_F1]     = VK_F1;
    t[KEY_INPUT_F2]     = VK_F2;
    t[KEY_INPUT_F4]     = VK_F4;
    t[KEY_INPUT_F5]     = VK_F5;
    t[KEY_INPUT_F6]     = VK_F6;
    t[KEY_INPUT_RALT]   = VK_RMENU;
    t[KEY_INPUT_UP]     = VK_UP;
    t[KEY_INPUT_LEFT]   = VK_LEFT;
    t[KEY_INPUT_RIGHT]  = VK_RIGHT;
    t[KEY_INPUT_DOWN]   = VK_DOWN;

    // Any key can be bound in the key config, so ask Windows about the codes not listed above
    // (codes from 0x80 are the extended keys, which take the 0xE0 prefix).
    for(UINT i = 1; i < std::size(t); ++i) {
        if(t[i] == 0)
            t[i] = static_cast<unsigned char>(MapVirtualKeyW(i < 0x80 ? i : 0xE000 | (i & 0x7F), MAPVK_VSC_TO_VK_EX));
    }
    return t;
}

void FillKeysNative(std::array<char, MAX_KEY_NUM>& dst)
{
    // GetAsyncKeyState はほかのアプリへの入力も拾うので、自分のウィンドウが前面のときだけ読む
    if(!IsForeground()) {
        dst.fill(0);
        return;
    }

    const unsigned char* map = dik_to_vk();
    for(int i = 0; i < KEYBOARD_KEY_NUM; ++i) {
        const unsigned char vk = map[i];
        dst[i] = (vk != 0 && (GetAsyncKeyState(vk) & 0x8000)) ? 1 : 0;
    }
}

//-----------------------------------------------------------------------
//! keys_配列検証用
//! @param  [in]    keyID   キー種別
//! @return キー種別が範囲外であればtrueが返ります。
//-----------------------------------------------------------------------
bool IsOverKeyNum(u32 keyID)
{
    return (keyID >= MAX_KEY_NUM);
}
};    // namespace

//---------------------------------------------------------------------------
// パッドがつながっているか
//---------------------------------------------------------------------------
bool IsPadConnected(int pad)
{
    return pad >= 0 && pad < PAD_MAX && pad_connected[pad];
}

//---------------------------------------------------------------------------
// 仮想パッドのボタンを押す
//---------------------------------------------------------------------------
void PressVirtualPad(int pad, PadButton button)
{
    if(pad >= 0 && pad < VIRTUAL_PAD_MAX)
        virtual_keys[VirtualPadKey(pad, button) - VIRTUAL_KEY_START] = 1;
}

//---------------------------------------------------------------------------
// 初期化
//---------------------------------------------------------------------------
void InputKeyInit()
{
    std::fill(key_count.begin(), key_count.end(), 0);

    // 以下同じ意味です
    //std::fill_n( key_count, MAX_KEY_NUM, 0 );

    /*
		for( int i = 0; i < MAX_KEY_NUM; ++i )
		{
			keys[ i ] = 0;
		}
		*/
}

//---------------------------------------------------------------------------
// 更新
//---------------------------------------------------------------------------
int InputKeyUpdate()
{
    primary++;
    primary %= face::Num;

    if(UseNativeInput())
        FillKeysNative(keys[key_now()]);
    else
        GetHitKeyStateAll(keys[key_now()].data());
    FillPads(keys[key_now()]);

    // ポーズ中は押す側が動かないので、押しているボタンを解除まで残しておく
    std::copy(virtual_keys.begin(), virtual_keys.end(), keys[key_now()].begin() + VIRTUAL_KEY_START);
    if(!Scene::IsPause())
        virtual_keys.fill(0);

    // ポーズの時はF1,F2しか効かないようにしておく
    if(Scene::IsPause()) {
        for(int i : {KEY_INPUT_F1, KEY_INPUT_F2}) {
            if(keys[key_now()][i] != 0) {
                key_count[i]++;
                if(key_count[i] >= CHAR_MAX)
                    key_count[i] = CHAR_MAX;
                continue;
            }
            key_count[i] = 0;
        }
        //で、解除見込みの場合の時は、すべてのキーを読み取る
        if(IsKeyDown(KEY_INPUT_F1) || IsKeyDown(KEY_INPUT_F2)) {
            key_count[KEY_INPUT_F1] = 0;
            key_count[KEY_INPUT_F2] = 0;

            for(int i = 0; i < MAX_KEY_NUM; ++i) {
                if(keys[key_now()][i] != 0) {
                    key_count[i]++;
                    if(key_count[i] >= CHAR_MAX)
                        key_count[i] = CHAR_MAX;
                    continue;
                }

                key_count[i] = 0;
            }
        }
    }
    else {
        for(int i = 0; i < MAX_KEY_NUM; ++i) {
            if(keys[key_now()][i] != 0) {
                key_count[i]++;
                if(key_count[i] >= CHAR_MAX)
                    key_count[i] = CHAR_MAX;
                continue;
            }

            key_count[i] = 0;
        }
    }
    return 0;
}
//---------------------------------------------------------------------------
// 終了
//---------------------------------------------------------------------------
void InputKeyExit()
{
}

//---------------------------------------------------------------------------
// 指定キーの1回だけ押下検証
//---------------------------------------------------------------------------
bool IsKeyOn(int keyID)
{
    if(ImGui::IsAnyItemActive())
        return false;

    if(IsOverKeyNum(keyID))
        return false;
    return (key_count[keyID] == 1);
}

//---------------------------------------------------------------------------
// 指定キーが押されていない検証
//---------------------------------------------------------------------------
bool IsKeyRelease(int keyID)
{
    if(ImGui::IsAnyItemActive())
        return false;

    if(IsOverKeyNum(keyID))
        return false;
    return (key_count[keyID] == 0);
}

//---------------------------------------------------------------------------
// 指定キーの長押し検証
//---------------------------------------------------------------------------
bool IsKeyRepeat(int keyID, u32 frame)
{
    if(ImGui::IsAnyItemActive())
        return false;

    if(IsOverKeyNum(keyID))
        return false;
    return (key_count[keyID] >= frame);
}

//---------------------------------------------------------------------------
// 指定キーの検証
//---------------------------------------------------------------------------
bool IsKey(int keyID)
{
    if(ImGui::IsAnyItemActive())
        return false;

    return keys[key_now()][keyID];
}

//---------------------------------------------------------------------------
// Windowsポンプに合わせた命名
//---------------------------------------------------------------------------
bool IsKeyDown(int keyID)
{
    if(ImGui::IsAnyItemActive())
        return false;

    return keys[key_now()][keyID] && !keys[key_old()][keyID];
}
bool IsKeyUp(int keyID)
{
    if(ImGui::IsAnyItemActive())
        return false;

    return !keys[key_now()][keyID] && keys[key_old()][keyID];
}

}    // namespace Input
