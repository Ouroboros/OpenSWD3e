#pragma once

#include <array>
#include <memory>

#include "core/types.h"
#include "res/act_state.h"

namespace swd3e::smooth
{

class HudFrame;
class Scene;

}  // namespace swd3e::smooth

namespace swd3e
{

class ActArchive;
class AudioManager;
class Painter;
class Random;
class TswArchive;
struct BattleServices;
struct Picture;

// A battle animation loaded picture by picture (0xC4 bytes in the original): its playback, the pictures of its frames
// (at most six, loaded directly and shifted), the position, the wave mode of 'WT' and the act id.
struct BattleAnimation
{
    static constexpr int Pictures = 6;

    ActState act;                                             // +0x00
    i32 unkA4 = 0;                                            // +0xA4 (no code reads it)
    std::array<std::unique_ptr<Picture>, Pictures> pictures;  // +0xA8 swd3e: six 0x14-byte picture headers kept inline
    i32 x = 0;                                                // +0x120
    i32 y = 0;                                                // +0x124
    i32 wave = 0;                                             // +0x128
    u16 id = 0;                                               // +0x12C
};

// The drawing helpers of the battle screen and the menus (0x00450270..0x004512B0, 0x00451420..0x00451730): pictures,
// gauges, numbers, scroll bars, the coin toss and the timing bar, with the small looping animations they keep.
// swd3e: the roulette of the dragon treasure (accessory kind 0x25): up to four spinning digits the player stops one by
// one (DrawRoulette), its number the damage, its prize by the digits (RouletteBonus).
struct Roulette
{
    static constexpr i32 BaseDigits = 2;
    static constexpr u8 TopDigit = 9;
    static constexpr u32 Digits = 10;
    static constexpr int SlowPeriod = 3;  // the first two digits step every third frame
    static constexpr std::array<u8, 4> InitialTops = {5, 5, 0, 0};

    std::array<u8, 4> tops = InitialTops;  // 0x004BF004 the top value of each digit
    i32 digits = BaseDigits;               // 0x004BF008
    i32 stopped = 0;                       // 0x0050CDD8 (a byte) the digits stopped
    std::array<i8, 4> result = {};         // 0x0050CDDC the stopped digits
    std::array<u8, 4> spinning = {};       // 0x0050CDE0 the digits shown while they spin
    std::array<u8, 4> spins = {};          // 0x0050C324 the frames since each stepped
    std::array<char, 0x40> text = {};      // 0x0050CDE4 the prize announced
};

class BattleHud
{
    friend class smooth::HudFrame;

public:
    // The marks of the timing bar (0x004BEFFC).
    static constexpr std::array<u16, 3> TimingMarks = {20, 40, 55};
    static constexpr u32 InitialCoinDelay = 0x10001;
    static constexpr u16 NotLoaded = 0xFFFF;

    BattleHud(Painter& painter, TswArchive& archive, ActArchive& acts, Random& random, AudioManager& audio);

    // The rebuild's smooth battle: the services its draws are handed to (BattleServices::frame), set once the battle's
    // services are built.
    void Attach(BattleServices& battle);

    int DrawPictureFrame0(int id, int x, int y);
    int DrawPortrait(u16 index, int x, int y, int dim);
    int DrawArrow(int x, int y, int slot);
    int DrawBar(int id, int frame, int x, int y, int width);
    int DrawPictureFrame(int id, int frame, int x, int y);
    int DrawGauge(int id, int x, int y, int fill);
    int DrawGaugeAlt(int id, int x, int y, int fill);
    int DrawGaugeWide(int id, int x, int y, u16 fill);
    int DrawSmallNumber(int font, int value, int x, int y);
    int DrawNumber(i16 font, int value, int x, int y);
    u16 DrawNumberDigit(u32 divisor);
    int DrawSlotAnimation(int id, int slot, int x, int y);
    int FillColor(int x, int y, int width, int height, u32 color);
    i16 SetMeterLimit(i16 limit);
    int AddToMeter(i16 amount);
    int ResetMeter();
    void DrawMeter(int x, int y, smooth::Scene& scene);
    void RaiseRoulette();
    void SetupRoulette(i16 steps);
    void ResetRoulette();
    int DrawRoulette(int x, int y, i32& value, int stop);
    u16 RouletteBonus();
    int DrawGrowing(int slot, int id, int x, int y, smooth::Scene& scene);
    int DrawPicturePalette(int id, int x, int y);
    void DrawTileBox(int id, int x, int y, int columns, int rows, i8 fill);
    int DrawEffectAt(int id, int action, int x, int y, int mirror);
    int ResetEffectAt();
    int DrawCursorAnimation(int id, int x, int y);
    int DrawRoleIcon(int action, int x, int y);
    u16 DrawDigit(int font, int digit, int x, int y);
    int DrawScrollBar(u16 id, int x, int y, int rows, int offset, int style);
    int DrawCoinToss();
    int DrawTimingBar(int x, int y);
    int DrawTallGauge(int x, int y, int level, int levels);
    int DrawAnimation(BattleAnimation& animation);
    int FreeAnimation(BattleAnimation& animation);
    int LoadAnimation(BattleAnimation& animation, int unused, int x, int y, u16 id, u16 divisor);
    int PlayAnimationShifted(BattleAnimation& animation, int unused, int amount);

    std::array<u8, 4> portraitHighlight = {};  // 0x00537480 roles outlined in green (hitFading follows)
    ActState scrollAct;                        // 0x0050C1B0 shared by the scroll bar and the coin toss
    ActState effectAct;                        // 0x0050C258
    i32 timingCounter = 0;                     // 0x0050C2FC low word: the needle * 2 (0x8000 when done)
    i32 scrollStep = 0;                        // 0x0050C304
    i32 scrollThumbY = 0;                      // 0x0050C308
    i32 numberX = 0;                           // 0x0050C310
    i32 numberY = 0;                           // 0x0050C314
    i32 numberStarted = 0;                     // 0x0050C318
    u16 digitMode = 0;                         // 0x0050C31C 0x4000 / 0x8000: digits drawn in mode 0x20
    i32 numberValue = 0;                       // 0x0050C320
    const Picture* lastPicture = nullptr;      // 0x0050C328
    ActState roleIconAct;                      // 0x0050C330
    i32 scrollThumbBottom = 0;                 // 0x0050C3D4
    i32 scrollTrackBottom = 0;                 // 0x0050C3D8
    i32 coinZoom = 0;  // 0x0050C3DC (swd3e) the coin toss: the spin shrinks by it, the end grows by five times it
    std::array<ActState, 8> slotActs;             // 0x0050C3F8
    i32 scrollThumbTop = 0;                       // 0x0050C918
    i32 scrollTrackTop = 0;                       // 0x0050C91C
    i32 scrollCount = 0;                          // 0x0050C920 items in the list
    i32 scrollFirst = 0;                          // 0x0050C924 first visible item
    u16 timingHit = 0;                            // 0x0050C934
    ActState cursorAct;                           // 0x0050C938
    ActState coinFaceAct;                         // 0x0050CA88 (swd3e) the face of the tossed coin
    u32 numberFont = 0;                           // 0x0050CB2C high word: the picture of DrawNumber's digits
    std::array<ActState, 4> arrowActs;            // 0x0050CB30
    i32 coinFrames = 0;                           // 0x0050CDC8 the frames of the toss (1: the face shown)
    u32 coinState = 0;                            // 0x0050CDCC low word: the side, high word: the wins
    u32 coinDelay = BattleHud::InitialCoinDelay;  // 0x004BEFF4 low word: the delay, high word: the countdown
    // swd3e: the meter (picture 0x2397) of DrawMeter.
    i32 meterLevel = 0;    // 0x0050CDD0 the level shown, in pixels
    i16 meterValue = 0;    // 0x0050CDD4
    i16 meterLastAdd = 0;  // 0x0050CDD6
    i16 meterLimit = 100;  // 0x004BF002 its top
    i32 meterShown = 0;    // 0x00577368 1: the meter shows
    Roulette roulette;
    std::array<i32, 3> growWidth = {};   // 0x0050C3E0 (swd3e) the zoom DrawGrowing adds by slot
    std::array<i32, 3> growHeight = {};  // 0x0050C3EC
    std::array<i32, 3> growFrames = {};  // 0x0050C928

private:
    const Picture* Select(int id, int frame);
    void Draw(const Picture* picture, int x, int y, int width, int height, u32 mode);
    const Picture* RunScroll(u16 id, int action);

    Painter& painter;
    TswArchive& archive;
    ActArchive& acts;
    Random& random;
    AudioManager& audio;
    BattleServices* services = nullptr;
};

}  // namespace swd3e
