#pragma once

#include <list>
#include <memory>
#include <string>
#include <vector>

#include "core/types.h"
#include "file/file.h"
#include "platform/audio_device.h"

namespace swd3e
{

// A sample voice of SoundEffects with the sound id it plays (Miles user data 0 in the original).
struct SampleNode
{
    VoiceHandle voice;
    int id = 0;
};

// An all.snd index entry: the sound image is shared by the samples playing it.
struct SoundEntry
{
    u32 offset = 0;     // 0: no sound
    u32 sizeFlags = 0;  // bits 0-25 the size, 26-27 the header kind (0: a fmt record without the RIFF header)
    i32 users = 0;      // playing samples of `data`
    std::shared_ptr<std::vector<u8>> data;
};

// Sound effects of all.snd (the object at 0x004C8450; the original derives it from cFile): the digital output, up to
// 16 sample voices, the 3000-entry index and the loaded sound images.
class SoundEffects
{
public:
    static constexpr int Sounds = 3000;

    // Sound effect ids in all.snd.
    enum Sound : u16
    {
        KnockBackSound = 5,
        BattleTalkSound = 0x1E,
        TimingSound = 0x2C,    // timing bar hit, full fury gauge, level-up panel
        OpenSound = 0x2D,      // panel open, inventory sort
        MoveSound = 0x2E,      // menu cursor move, timer tick, coin tick
        StepBackSound = 0x2F,  // battle step back, run away
        DefeatSound = 0x31,
        SwarmSound = 0x3E,
        GlowEndSound = 0x6A,
        ChosenSound = 0x8B,   // menu confirm / skill used
        RefusedSound = 0x8C,  // menu/text/retreat/shop refused
        SpentSound = 0xB8,    // item spent, key swap, empty save slot
        ShopCountSound = 0xB9,
        RouletteStartSound = 0xBA,
        MenuOpenSound = 0xBB,  // menu open, page switch, shop stage
        ShopMoveSound = 0xBF,
        ChoiceSound = 0xC0,  // battle talk choice, battle intro
        SavePageSound = 0xC2,
        WobbleSound = 0xEB,
        RoleSound = 0x107,  // role tab / altar switch / key row / save slot
        BattleStepSound = 0x10F,
        BoomerangSound = 0x114,
        ActionFailedSound = 0x116,     // steal / special action failed
        ActionSucceededSound = 0x117,  // steal / effect / coin stop / items returned
        RollSound = 0x125,             // roulette digit roll, level-up stat roll
        LevelUpSound = 0x12B,
        VictorySound = 0x12C,
        RippleSound = 0x142,
        LearnedSound = 0x160,
        CoinFaceSound = 0x197,
        AltarDoneSound = 0x208,
        BossRumbleSound = 0x229,
        BossFlashSound = 0x233,
        FadeOutSound = 0x29B,  // swd3e (swd32: StepBackSound)
        AltarMorphSound = 0x2BD,
        AltarOpenSound = 0x2BF,
        FurySound = 0x2FD,
    };

    explicit SoundEffects(AudioDevice& device);
    ~SoundEffects();
    SoundEffects(const SoundEffects&) = delete;
    SoundEffects& operator=(const SoundEffects&) = delete;

    bool Open(const std::u8string& directory);
    bool Close();
    bool IsOpen() const;
    bool IsEnabled() const;
    int Play(int id, int volume, int pan, int loops);
    int Stop(int id);
    bool StopAll();
    int SetVolume(int id, int volume);
    int SetPan(int id, int pan);
    bool Update();
    bool FreeNode(std::unique_ptr<SampleNode> node);
    std::unique_ptr<SampleNode> AllocNode();
    SampleNode* PushActive(std::unique_ptr<SampleNode> node);
    SampleNode* Find(int id);
    std::unique_ptr<SampleNode> Unlink(int id);
    bool HasDriver() const;
    bool LoadIndex(const std::u8string& directory);
    bool FreeIndex();
    std::shared_ptr<std::vector<u8>> LoadSound(int id);
    const std::string& Error() const;

private:
    void ReleaseSound(const SampleNode& node);

    AudioDevice& device;
    File file;
    bool driver = false;
    bool opened = false;
    bool enabled = false;
    int voices = 0;
    int rate = 0;
    int bits = 0;
    int channels = 0;
    std::string configuration;
    std::string error;
    std::list<std::unique_ptr<SampleNode>> active;
    std::vector<std::unique_ptr<SampleNode>> free;  // the last one is the head of the original's free list
    std::vector<SoundEntry> table;
};

}  // namespace swd3e
