#include <algorithm>
#include <array>
#include <span>
#include <string>

#include "core/error_box.h"
#include "core/format.h"
#include "draw/painter.h"
#include "font/text_font.h"
#include "game/databases.h"
#include "game/game.h"
#include "menu/menu.h"
#include "menu/menu_list.h"
#include "org/fame.h"
#include "platform/display.h"
#include "text/big5.h"
#include "ui/ui_draw.h"

namespace swd3e
{

namespace
{

constexpr int kRows = 0xA;              // the list's rows
constexpr std::size_t kTriedStats = 4;  // EquipPage::stats: the role chosen with the object tried
constexpr int kWordShift = 16;
constexpr u32 kWordMask = 0xFFFF;
constexpr i32 kDescriptionSlide = 0x100;

// EquipStats.
constexpr std::size_t kStatsRead = 0x11;
constexpr std::size_t kAttackStat = 6;
constexpr std::size_t kDefenseStat = 7;
constexpr std::size_t kAgilityStat = 9;
constexpr std::size_t kAttackBonusStat = 0xF;
constexpr std::size_t kDefenseBonusStat = 0x10;
constexpr std::size_t kPercentStat = 0x11;
constexpr std::size_t kProficiencyStat = 0x12;
constexpr std::size_t kFameStat = 0x13;
constexpr std::size_t kShareStat = 0x14;
constexpr i32 kFamePercent = 5;
constexpr u32 kHighWord = 0xFFFF0000;  // the extra figures are written as words over -1

// The mouse areas.
constexpr u32 kSlotsTop = 0x68;
constexpr u32 kSlotsBottom = 0x19C;
constexpr u32 kSlotsLeft = 0xC8;
constexpr u32 kSlotsRight = 0x1B2;
constexpr u32 kSlotHeight = 0x1C;
constexpr i32 kListBottom = 0xD0;
constexpr i32 kListTopMargin = 0xC;
constexpr i32 kListRight = 0x25C;
constexpr i32 kListLeftMargin = 0x22;
constexpr u32 kListRowHeight = 0x15;
constexpr u32 kBarLeft = 0x262;
constexpr u32 kBarRight = 0x272;
constexpr i32 kBarUpTop = 0x66;
constexpr i32 kBarUpBottom = 0x74;
constexpr i32 kBarDownTop = 0x130;
constexpr i32 kBarDownBottom = 0x140;
// The role tabs above the page (0x00445800): a click on the first sets the tab before the first and steps on.
constexpr i32 kTabsTop = 0x10;
constexpr i32 kTabsBottom = 0x30;
constexpr std::array<i32, 3> kTabLeft = {0x28, 0x5A, 0x8C};
constexpr i32 kTabWidth = 0x20;

// The texts.
constexpr std::u8string_view kNoObjects = u8"沒有物品";       // 0x004BEA88
constexpr std::u8string_view kBareHanded = u8"無法空手戰鬥";  // 0x004BEA94
constexpr std::u8string_view kAttackLabel = u8" 攻擊";        // 0x004BEB14
constexpr std::u8string_view kDefenseLabel = u8" 防禦";       // 0x004BEAFC
constexpr std::u8string_view kAgilityLabel = u8" 敏捷";       // 0x004BEAF4
constexpr std::u8string_view kSkillLabel = u8" 熟練";         // 0x004BEAEC
constexpr std::u8string_view kGrowthLabel = u8" 成長";        // 0x004BEAD4
constexpr std::u8string_view kKnownLabel = u8" 辨識";         // 0x004BEABC
// The names of the slots (0x004BEB30..0x004BEB68, built on the stack in this order).
constexpr std::array<std::u8string_view, static_cast<int>(Party::LastEquipmentSlot) + 1> kSlotNames = {
    u8"武器",
    u8"頭部",
    u8"身體",
    u8"手部",
    u8"足部",
    u8"飾品",
    u8"    ",
    u8"法寶",
    u8"    ",
    u8"護駕",
    u8"    ",
};

constexpr std::string_view kSlotFormat = "%-7s%-12s";
constexpr std::string_view kRowFormat = "%-12s %2d";
constexpr std::string_view kEmptyFormat = "%-12s";
constexpr std::string_view kStatFormat = "%-6s%5d";
constexpr std::string_view kNumberFormat = "%d";
constexpr std::string_view kNewValueFormat = "%-5d";
constexpr std::string_view kPercentFormat = "%-6s%5d%%";
constexpr std::string_view kSkillFormat = "%-6s%5d%% +%d";
constexpr std::string_view kGrowthFormat = "%-6s%5d/%-5d";

// The layout.
constexpr std::size_t kTopColor = 6;  // 0x004AF738: the low word of TextColors::primary[6] (converted at start)
constexpr int kDim = -4;
constexpr i32 kDescriptionUp = 0x154;
constexpr int kDescriptionBoxX = 0xD8;
constexpr int kDescriptionBoxUp = 8;
constexpr int kDescriptionBoxWidth = 0x184;
constexpr int kDescriptionBoxBottom = 0x1E6;
constexpr int kDescriptionTextX = 0xDC;
constexpr int kDescriptionFrameRight = 0x254;
constexpr int kDescriptionFrameBottom = 0x1D6;
constexpr i32 kSlideStart = 0x190;
constexpr i32 kListStartX = 0x1E8;
constexpr i32 kListStartY = 0x78;
constexpr i32 kFirstFaceAction = 0x2D;
constexpr int kFirstFaceX = 0xC8;
constexpr int kSecondFaceX = 0x140;
constexpr int kThirdFaceX = 0x1B8;
constexpr int kFacesY = 0x3E;
constexpr int kListBoxLeft = 0x24;
constexpr int kStatsBoxY = 0x152;
constexpr int kStatsBoxWidth = 0xAA;
constexpr int kStatsBoxHeight = 0x4E;
constexpr int kListBoxMode = 4;
constexpr int kSlotsBoxX = 0xC8;
constexpr int kSlotsBoxY = 0x60;
constexpr int kSlotsBoxWidth = 0xEA;
constexpr int kSlotsBoxHeight = 0x148;
constexpr int kSlotsFrameLeft = 0xD0;
constexpr int kSlotsFrameTop = 0x68;
constexpr int kSlotsFrameRight = 0x1AC;
constexpr int kSlotsFrameBottom = 0x1A0;
constexpr int kSlotsWidth = 0xFC;
constexpr int kListBoxUp = 0x10;
constexpr int kListBoxWidth = 0x96;
constexpr int kListBoxHeight = 0xD2;
constexpr int kRowTextLeft = 0x1E;
constexpr int kRowTextUp = 0xE;
constexpr int kRowHighlightLeft = 0x29;
constexpr int kRowHighlightUp = 0xF;
constexpr int kRowHighlightWidth = 0xA0;
constexpr int kRowHighlightHeight = 0x14;
constexpr int kBarOffsetX = 0x7A;
constexpr int kBarUp = 4;
constexpr int kBarHeight = 0xBA;
constexpr int kSecondBarOffsetX = 0xC4;
constexpr int kSecondBarDown = 9;
constexpr int kSecondBarHeight = 0xCA;
constexpr int kRefusedX = 0xFE;
constexpr int kRefusedY = 0xE4;
constexpr int kRefusedWidth = 0x84;
constexpr int kRefusedHeight = 0x16;
constexpr int kSlotRowDown = 4;
constexpr int kSlotRowHeight = 0x1C;
constexpr int kSlotTextX = 5;
constexpr int kSlotTextDown = 2;
constexpr int kSlotHighlightNarrow = 0x16;
constexpr i32 kSlotPicturesAction = 0xD;
constexpr int kSlotPictureX = 0x38;
// The slot pictures 0..7 of act 0x232A action 0xD, beside the slots 0..5, 7 and 9.
constexpr std::array<int, 8> kSlotPictureY = {6, 0x22, 0x3E, 0x5A, 0x76, 0x92, 0xCA, 0x102};
constexpr int kStatsX = 0x1C8;
constexpr int kAttackY = 0x152;
constexpr int kDefenseY = 0x166;
constexpr int kAgilityY = 0x17A;
constexpr int kExtraY = 0x18E;
constexpr int kAttackTopX = 0xFA;
constexpr int kDefenseTopX = 0x172;
constexpr int kAgilityTopX = 0x1EA;
constexpr int kArrowX = 0x22E;
constexpr int kNewValueX = 0x23E;

// The resistances (0x00447E40).
constexpr std::size_t kShownResistances = 5;   // Menu::roleResistances: the first five of RoleRecord::resistances
constexpr i32 kMagicResistancePercent = 0x50;  // a magic's resistance: this percent of its proficiency
constexpr i32 kResistanceTop = 100;

}  // namespace

// swd3e.exe 0x00445640: the equipment page opened (on the first tab when none is raised): the list of the first
// slot, the stats, its description
void Menu::EquipEnter()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    page.takenOff = ItemLink();
    page.inventoryHead = owner.party.inventory.get();

    if (this->roleTab == Menu::NoTab)
    {
        this->roleTab = 0;
    }

    page.openedAt = this->frames;
    page.worn = RoleRecord{};
    page.shown = 0;
    page.row = 0;
    page.top = 0;
    page.count = 0;
    page.slot = 0;
    page.stage = 0;
    page.firstShown = nullptr;
    page.objects.reset();
    this->EquipFillList();
    this->gauge.id = 0;
    page.slide = 0;

    for (auto& stats : page.stats)
    {
        stats.fill(0);
    }

    this->EquipComputeStats();
    this->EquipDescribeSlot();
    this->descriptionSlide = 0;
    page.described = nullptr;
    page.scrollArrows = 0;
    this->descriptionTop = Menu::DescriptionHidden;
    page.previousStage = EquipPage::NoStage;
    page.listX = kListStartX;
    page.listY = kListStartY;
}

// swd3e.exe 0x00445760: the equipment page left (also the end of Escape from the slots, 0x004465D0): the list's
// objects back in the inventory, every slot's count 1 again
void Menu::EquipLeave()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    this->EquipReturn();
    page.shown = 0;
    page.row = 0;
    page.top = 0;
    page.count = 0;
    page.slot = 0;
    page.stage = 0;
    page.firstShown = nullptr;

    for (std::unique_ptr<ItemNode>& slot : owner.party.equipment)
    {
        if (slot != nullptr)
        {
            slot->count = 1;
            slot->pending = 0;
        }
    }

    page.savedBeforeFrame = nullptr;
}

// The description of the object in the slot chosen (inline in the equipment page).
void Menu::EquipDescribeSlot()
{
    const ItemNode* worn = this->EquipSlotNode();
    this->description = worn != nullptr ? ObjectDescription(this->game.databases.mapsData, worn->id) : std::string();
}

// The description of the object of the row chosen (inline in the equipment page).
void Menu::EquipDescribeRow()
{
    const EquipPage& page = this->equip;
    const ItemNode* chosen = ItemAfter(page.top + page.row, page.objects);
    this->description =
        chosen != nullptr ? ObjectDescription(this->game.databases.mapsData, chosen->id) : std::string();
}

// The party role of the tab raised (0x00441960 of Menu::roleTab, inline in the equipment and skills pages). Past the
// roles listed the original reads before the party's records; here the first role is taken.
int Menu::TabRole() const
{
    const int role = this->VisibleRole(this->roleTab);
    return role >= 0 && role < Party::Roles ? role : 0;
}

// The object in the slot chosen of the role chosen (inline in the equipment page).
ItemNode* Menu::EquipSlotNode()
{
    const auto at = static_cast<std::size_t>(Party::SlotsPerRole * this->TabRole() + this->equip.slot);
    std::array<std::unique_ptr<ItemNode>, Party::Roles * Party::SlotsPerRole>& equipment = this->game.party.equipment;
    return at < equipment.size() ? equipment[at].get() : nullptr;
}

// swd3e.exe 0x00446E40: the objects of `source` that fit slot `slot` and the role chosen can use moved into the page's
// list in the order of their ids
void Menu::EquipTake(ItemLink& source, int slot)
{
    EquipPage& page = this->equip;
    page.objects.reset();
    const u32 kind =
        Party::SlotKinds[static_cast<std::size_t>(std::clamp(slot, 0, static_cast<int>(Party::LastEquipmentSlot)))];
    // 0x004AACCC: the role bits by party role
    const u16 role = static_cast<u16>(ObjectData::FirstRoleBit >> this->TabRole());
    ItemLink* link = &source;

    while (*link != nullptr)
    {
        const ItemNode& node = **link;

        if ((node.record.data.kind & kind & ~ItemNode::PendingKind) != kind || (node.record.data.usableBy & role) == 0)
        {
            link = &(*link)->next;
            continue;
        }

        std::unique_ptr<ItemNode> moved = std::move(*link);
        *link = std::move(moved->next);
        InsertItemById(page.objects, std::move(moved));
    }
}

// The rows shown from the first one shown (at most ten) (inline in 0x00446F30)
void Menu::EquipCountShown()
{
    EquipPage& page = this->equip;
    page.shown = 0;

    for (const ItemNode* node = page.firstShown; node != nullptr && page.shown < kRows; node = node->next.get())
    {
        ++page.shown;
    }
}

// swd3e.exe 0x00446F30: the list of the slot chosen made from the inventory, the empty entry last when the slot holds
// an object (or nothing fits)
void Menu::EquipFillList()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    this->EquipTake(owner.party.inventory, page.slot);
    const ItemNode* worn = this->EquipSlotNode();

    if ((worn != nullptr && worn->id != ItemNode::Empty) || page.objects == nullptr)
    {
        ItemLink* last = &page.objects;

        while (*last != nullptr)
        {
            last = &(*last)->next;
        }

        *last = NewEmptyItem();
    }

    page.count = CountItems(page.objects);
    page.top = 0;
    page.row = 0;
    page.firstShown = page.objects.get();
    this->EquipCountShown();
}

// swd3e.exe 0x00446FD0: the list's objects back at the front of the inventory one by one (their order turns around);
// the empty entry freed
void Menu::EquipReturn()
{
    EquipPage& page = this->equip;
    ItemLink& inventory = this->game.party.inventory;

    while (page.objects != nullptr)
    {
        std::unique_ptr<ItemNode> node = std::move(page.objects);
        page.objects = std::move(node->next);

        if (node->id != ItemNode::Empty)
        {
            node->next = std::move(inventory);
            inventory = std::move(node);
        }
    }
}

// swd3e.exe 0x004478D0: the stats of the four roles as they wear their equipment, then of the role chosen with the
// object tried, the slot's extra figure, the bonuses of the role's equipment and the four roles' resistances
void Menu::EquipComputeStats()
{
    EquipPage& page = this->equip;

    for (int role = 0; role < Party::Roles; ++role)
    {
        this->EquipRoleStats(role, page.stats[static_cast<std::size_t>(role)]);
    }

    const ItemNode* tried = this->EquipTried();
    this->EquipTryStats(this->TabRole(), page.slot, page.stats[kTriedStats], tried);
    this->EquipExtraStats(tried, page.stats[kTriedStats]);
    this->EquipSumBonuses();
    this->EquipResistances();
}

// swd3e.exe 0x00447970: the object tried: the one in the slot, or the row chosen on the list
const ItemNode* Menu::EquipTried()
{
    const EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        return this->EquipSlotNode();
    }

    if (page.stage != 1)
    {
        return nullptr;
    }

    ItemNode* node = nullptr;
    SkipItems(page.top + page.row, page.objects, node);
    return node;
}

// swd3e.exe 0x004479D0: the stats of role `role` wearing its sixteen slots. The original starts from the record of the
// role chosen, not of `role`.
void Menu::EquipRoleStats(int role, EquipStats& stats)
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    page.worn = owner.party.roles[static_cast<std::size_t>(this->TabRole())];

    for (int slot = 0; slot < Party::SlotsPerRole; ++slot)
    {
        const ItemNode* worn = owner.party.equipment[static_cast<std::size_t>(Party::SlotsPerRole * role + slot)].get();

        if (worn != nullptr)
        {
            ApplyObject(page.worn, worn->record.data, owner.database);
        }
    }

    this->EquipStatsOf(stats);
}

// swd3e.exe 0x00447A40: the stats of the role chosen with `tried` in slot `slot` (nothing there without one), the
// equipment bonuses starting from 0
void Menu::EquipTryStats(int role, int slot, EquipStats& stats, const ItemNode* tried)
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    page.worn = owner.party.roles[static_cast<std::size_t>(this->TabRole())];
    page.worn.attackBonus = 0;
    page.worn.defenseBonus = 0;
    stats.fill(0);

    for (int index = 0; index < Party::SlotsPerRole; ++index)
    {
        if (index == slot)
        {
            if (tried != nullptr)
            {
                ApplyObject(page.worn, tried->record.data, owner.database);
            }

            continue;
        }

        const ItemNode* worn =
            owner.party.equipment[static_cast<std::size_t>(Party::SlotsPerRole * role + index)].get();

        if (worn != nullptr)
        {
            ApplyObject(page.worn, worn->record.data, owner.database);
        }
    }

    this->EquipStatsOf(stats);
}

// swd3e.exe 0x00447AF0: the figures of the record worked on: the vitals and their maxima, the attributes, the dword at
// +0x20 as a word, the two equipment bonuses
void Menu::EquipStatsOf(EquipStats& stats)
{
    const RoleRecord& record = this->equip.worn;
    const std::array<i32, kStatsRead> values = {
        record.hitPoints,
        record.spirit,
        record.stamina,
        record.maxHitPoints,
        record.maxSpirit,
        record.maxStamina,
        record.strength,
        record.endurance,
        record.wisdom,
        record.agility,
        record.rapport,
        record.reaction,
        record.ailmentChance,
        record.evasion,
        static_cast<i16>(record.experience),
        static_cast<i16>(record.attackBonus),
        static_cast<i16>(record.defenseBonus),
    };

    std::copy(values.begin(), values.end(), stats.begin());
}

// swd3e.exe 0x00447BD0: the slot's extra figure of `tried`: a weapon its percent and share (the first counter list,
// written as words over -1, so a found percent keeps the high word 0xFFFF), a slot 7 or 8 object its proficiency and
// maximum, a slot 9 or 10 object its fame; -1 for none
void Menu::EquipExtraStats(const ItemNode* tried, EquipStats& stats)
{
    Game& owner = this->game;
    const EquipPage& page = this->equip;
    stats[kPercentStat] = -1;
    stats[kProficiencyStat] = -1;
    stats[kFameStat] = -1;

    if (tried == nullptr)
    {
        return;
    }

    const bool present = tried->id != ItemNode::Empty;

    if (page.slot == static_cast<int>(Party::WeaponSlot))
    {
        if (!present)
        {
            return;
        }

        auto percent = static_cast<u16>(stats[kPercentStat]);
        auto share = static_cast<u16>(stats[kShareStat]);
        FindCounterShare(owner.party.fame.lists[Fame::MasteryList], tried->id, percent, share, owner.database);
        stats[kPercentStat] = static_cast<i32>((static_cast<u32>(stats[kPercentStat]) & kHighWord) | percent);
        stats[kShareStat] = static_cast<i32>((static_cast<u32>(stats[kShareStat]) & kHighWord) | share);
    }

    if ((page.slot == static_cast<int>(Party::FirstAccessorySlot) ||
         page.slot == static_cast<int>(Party::SecondAccessorySlot)) &&
        present)
    {
        u16 maximum = 0;
        u16 value = 0;
        GetProficiency(owner.party.fame.lists[Fame::ProficiencyList], tried->id, maximum, value, owner.database);
        stats[kProficiencyStat] = static_cast<i32>(value | static_cast<u32>(maximum) << kWordShift);
    }

    if ((page.slot == static_cast<int>(Party::FirstGuardSlot) ||
         page.slot == static_cast<int>(Party::SecondGuardSlot)) &&
        present)
    {
        stats[kFameStat] =
            static_cast<u16>(FindCounterValue(owner.party.fame.lists[Fame::FameList], static_cast<i16>(tried->id)));
    }
}

// swd3e.exe 0x00447CA0: the maxima of the role chosen moved from what `removed` gives to what `added` gives (nothing
// added without one)
void Menu::EquipSwapVitals(const ItemNode* added, const ItemNode& removed)
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    RoleRecord& role = owner.party.roles[static_cast<std::size_t>(this->TabRole())];
    page.worn = RoleRecord{};

    if (removed.id != ItemNode::Empty)
    {
        ApplyObject(page.worn, removed.record.data, owner.database);
    }

    role.maxHitPoints = static_cast<i16>(role.maxHitPoints - page.worn.maxHitPoints);
    role.maxSpirit = static_cast<i16>(role.maxSpirit - page.worn.maxSpirit);
    role.maxStamina = static_cast<i16>(role.maxStamina - page.worn.maxStamina);
    page.worn = RoleRecord{};

    if (added == nullptr)
    {
        return;
    }

    if (added->id != ItemNode::Empty)
    {
        ApplyObject(page.worn, added->record.data, owner.database);
    }

    role.maxHitPoints = static_cast<i16>(role.maxHitPoints + page.worn.maxHitPoints);
    role.maxSpirit = static_cast<i16>(role.maxSpirit + page.worn.maxSpirit);
    role.maxStamina = static_cast<i16>(role.maxStamina + page.worn.maxStamina);
}

// swd3e.exe 0x00447DF0: the bonuses of the sixteen slots of the role chosen, from nothing
void Menu::EquipSumBonuses()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    page.bonuses = RoleRecord{};

    for (int slot = 0; slot < Party::SlotsPerRole; ++slot)
    {
        const ItemNode* worn =
            owner.party.equipment[static_cast<std::size_t>(Party::SlotsPerRole * this->TabRole() + slot)].get();

        if (worn != nullptr)
        {
            ApplyObject(page.bonuses, worn->record.data, owner.database);
        }
    }
}

// swd3e.exe 0x00447E40: the first five resistances of each party role, the one of its element (RoleRecord::ElementAt)
// raised by the objects of its first nine slots: a magic (slots 7 and 8) adds 80 percent of its proficiency (by its
// act word) when it has a resistance of that element, the most 100; another adds its resistance of the element. The
// sums are bytes and a negative one ends at 0.
void Menu::EquipResistances()
{
    Game& owner = this->game;

    for (int role = 0; role < Party::Roles; ++role)
    {
        const RoleRecord& record = owner.party.roles[static_cast<std::size_t>(role)];
        std::array<i8, kShownResistances>& shown = this->roleResistances[static_cast<std::size_t>(role)];

        for (std::size_t at = 0; at < kShownResistances; ++at)
        {
            shown[at] = static_cast<i8>(record.resistances[at]);
        }

        const auto element = static_cast<i8>(record.resistances[RoleRecord::ElementAt]);

        // The original adds to the byte at the element past the five (into the next role's or beyond the table).
        if (element < 0 || static_cast<std::size_t>(element) >= kShownResistances)
        {
            continue;
        }

        i8& value = shown[static_cast<std::size_t>(element)];

        for (int slot = 0; slot < static_cast<int>(Party::ResistanceSlots); ++slot)
        {
            const ItemNode* worn =
                owner.party.equipment[static_cast<std::size_t>(Party::SlotsPerRole * role + slot)].get();

            if (worn == nullptr)
            {
                continue;
            }

            const u8 resistance = worn->record.data.resistances[static_cast<std::size_t>(element)];

            if (slot == static_cast<int>(Party::FirstAccessorySlot) ||
                slot == static_cast<int>(Party::SecondAccessorySlot))
            {
                const auto proficiency = static_cast<u16>(FindCounterPercent(
                    owner.party.fame.lists[Fame::ProficiencyList],
                    static_cast<i16>(worn->record.data.act)
                ));

                if (resistance == 0)
                {
                    continue;
                }

                value = static_cast<i8>(value + kMagicResistancePercent * proficiency / kResistanceTop);

                if (value > kResistanceTop)
                {
                    value = static_cast<i8>(kResistanceTop);
                }

                continue;
            }

            value = static_cast<i8>(value + resistance);
        }

        if (value < 0)
        {
            value = 0;
        }
    }
}

// The list moved (inline in the equipment page's keys): the first row shown, the description and stats of the row.
void Menu::EquipListMoved(u16 arrows)
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    SkipItems(page.top, page.objects, page.firstShown);
    CountShown(page.firstShown, page.shown, kRows);
    this->EquipDescribeRow();
    this->EquipComputeStats();
    owner.audio.PlaySound(SoundEffects::MoveSound, owner.config.soundVolume);
    page.scrollArrows = static_cast<u16>(page.scrollArrows | arrows);
}

// Another slot chosen (inline in the equipment page's keys): its list made again, its description and the stats.
void Menu::EquipSlotMoved()
{
    Game& owner = this->game;
    this->EquipFillList();
    this->EquipDescribeSlot();
    this->EquipComputeStats();
    owner.audio.PlaySound(SoundEffects::MoveSound, owner.config.soundVolume);
}

// swd3e.exe 0x00445B20: down: the next slot (wrapping), on the list the next row
void Menu::EquipDown()
{
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();

        if (++page.slot > static_cast<int>(Party::LastEquipmentSlot))
        {
            page.slot = 0;
        }

        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        ListDown(page.count, page.top, page.row, page.shown);
        this->EquipListMoved(Menu::ScrollDown);
    }
}

// swd3e.exe 0x00445C20: up: the slot before (wrapping), on the list the row before
void Menu::EquipUp()
{
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();

        if (--page.slot < 0)
        {
            page.slot = static_cast<int>(Party::LastEquipmentSlot);
        }

        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        ListUp(page.top, page.row);
        this->EquipListMoved(Menu::ScrollUp);
    }
}

// swd3e.exe 0x00445D20: Page Down: the last slot, on the list a page of ten on
void Menu::EquipPageDown()
{
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();
        page.slot = static_cast<int>(Party::LastEquipmentSlot);
        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        ListPageDown(page.count, page.top, page.row, page.shown, kRows);
        this->EquipListMoved(Menu::ScrollDown);
    }
}

// swd3e.exe 0x00445E10: Page Up: the first slot, on the list a page of ten back
void Menu::EquipPageUp()
{
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();
        page.slot = 0;
        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        ListPageUp(page.top, page.row, kRows);
        this->EquipListMoved(Menu::ScrollUp);
    }
}

// swd3e.exe 0x00445F00: left: the slot before; on the list as up, then described again
void Menu::EquipLeft()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();

        if (--page.slot < 0)
        {
            page.slot = static_cast<int>(Party::LastEquipmentSlot);
        }

        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        this->EquipUp();
        this->EquipDescribeRow();
        this->EquipComputeStats();
        owner.audio.PlaySound(SoundEffects::MoveSound, owner.config.soundVolume);
    }
}

// swd3e.exe 0x00445FB0: right: the next slot; on the list as down, then described again
void Menu::EquipRight()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;

    if (page.stage == 0)
    {
        this->EquipReturn();

        if (++page.slot > static_cast<int>(Party::LastEquipmentSlot))
        {
            page.slot = 0;
        }

        this->EquipSlotMoved();
        return;
    }

    if (page.stage == 1)
    {
        this->EquipDown();
        this->EquipDescribeRow();
        this->EquipComputeStats();
        owner.audio.PlaySound(SoundEffects::MoveSound, owner.config.soundVolume);
    }
}

// swd3e.exe 0x00446060: Shift on the slots: the next tab (past the roles with a tab back to the first)
void Menu::EquipShift()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;

    if (page.stage != 0)
    {
        return;
    }

    // Menu::roleTab may be the tab before the first (a click on the first tab), which steps to 0 here.
    this->roleTab = static_cast<u16>(this->roleTab + 1);

    if (static_cast<i16>(this->roleTab) >= this->VisibleCount())
    {
        this->roleTab = 0;
    }

    this->EquipReturn();
    this->EquipFillList();
    FitListRow(page.count, page.top, page.row, page.shown);
    SkipItems(page.top, page.objects, page.firstShown);
    CountShown(page.firstShown, page.shown, kRows);
    this->EquipDescribeSlot();
    this->EquipComputeStats();
    owner.audio.PlaySound(SoundEffects::RoleSound, owner.config.soundVolume);
}

// swd3e.exe 0x00446120: Space or Enter: on the slots the list opens; on the list the row is put on (the weapon slot
// refuses to be emptied: "無法空手戰鬥"): the maxima change, the object leaves the list and the one taken off joins it
// (one of another kind goes to a list of its own and is lost); with the description open it closes; the refusal
// closes
void Menu::EquipSelect()
{
    EquipPage& page = this->equip;

    switch (page.stage)
    {
        case 0:
            ++page.stage;
            this->EquipDescribeRow();
            this->EquipComputeStats();
            return;

        case 1:
            this->EquipPutOn();
            return;

        case EquipPage::DescriptionStage:
        {
            const Handler saved = page.savedBeforeFrame;
            this->descriptionTop = Menu::DescriptionHidden;
            page.described = nullptr;
            this->descriptionSlide = 0;
            page.savedBeforeFrame = nullptr;
            page.stage = page.previousStage;
            this->beforeFrame = saved;
            return;
        }

        case EquipPage::RefusedStage:
            page.stage = 1;
            return;

        default:
            return;
    }
}

// The row chosen put on (inline in 0x00446120, stage 1): nothing without a row; the weapon slot refuses the empty
// entry.
void Menu::EquipPutOn()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    ItemNode* chosen = ItemAt(page.objects, static_cast<u16>(page.top + page.row));
    ItemNode* worn = this->EquipSlotNode();

    if (chosen == nullptr || worn == nullptr)
    {
        return;
    }

    if (page.slot == static_cast<int>(Party::WeaponSlot) && chosen->id == ItemNode::Empty)
    {
        page.stage = EquipPage::RefusedStage;
        owner.audio.PlaySound(SoundEffects::RefusedSound, owner.config.soundVolume);
        return;
    }

    ItemNode removed;
    removed.id = worn->id;
    removed.workCount = worn->workCount;
    removed.count = worn->count;
    removed.pending = worn->pending;
    removed.record = worn->record;
    this->EquipSwapVitals(chosen, removed);
    worn->id = chosen->id;
    worn->record = chosen->record;
    worn->count = 1;
    worn->pending = 0;
    worn->workCount = 0;
    worn->next.reset();
    const u16 putOn = chosen->id;
    AddItem(page.objects, putOn, -1, ItemCountMode::Pending, owner.database);
    const u32 kind = Party::SlotKinds[static_cast<std::size_t>(page.slot)];

    if ((removed.record.data.kind & kind) == kind || removed.id == ItemNode::Empty)
    {
        AddItem(page.objects, removed.id, 1, ItemCountMode::Count, owner.database);
        AddItem(page.objects, ItemNode::Empty, -1, ItemCountMode::Pending, owner.database);
        ItemLink leftover = std::move(page.objects);
        this->EquipTake(leftover, page.slot);

        if (worn->id != ItemNode::Empty || page.objects == nullptr)
        {
            bool noEmpty = true;
            ItemLink* last = &page.objects;

            while (*last != nullptr)
            {
                if ((*last)->id == ItemNode::Empty)
                {
                    noEmpty = false;
                }

                last = &(*last)->next;
            }

            if (noEmpty)
            {
                AddItem(*last, ItemNode::Empty, 1, ItemCountMode::Pending, owner.database);
            }
        }
    }
    else
    {
        AddItem(page.takenOff, removed.id, 1, ItemCountMode::Count, owner.database);
        // 0x004BEA5C, 0x004BEA6C
        ErrorBox(owner.errors, u8"裝備道具歸還", u8"卸下了種類不符的裝備(%d)", removed.id);
    }

    page.count = CountItems(page.objects);
    SkipItems(page.top, page.objects, page.firstShown);
    CountShown(page.firstShown, page.shown, kRows);
    FitListRow(page.count, page.top, page.row, page.shown);
    this->EquipDescribeSlot();
    --page.stage;
    this->EquipComputeStats();
    owner.audio.PlaySound(SoundEffects::MoveSound, owner.config.soundVolume);
}

// swd3e.exe 0x004465D0: Escape: from the slots the page closes (back to the shop when it opened the menu); from the
// list back to the slots; with the description open it closes; the refusal closes
void Menu::EquipCancel()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;

    switch (page.stage)
    {
        case 0:
        {
            // The code is a dword in the original, compared signed after the decrement.
            const i32 code = static_cast<i32>(this->code) - 1;
            this->code = static_cast<u16>(code);

            if (code <= 0)
            {
                owner.menuState = Game::NoMenu;
            }

            if ((this->openedOnEquipment & 1) != 0)
            {
                owner.menuState = Game::MenuActsReset | Game::ItemChoiceMenu;
            }

            this->SetPage(this->code);
            this->EquipReturn();
            this->EquipLeave();
            return;
        }

        case 1:
            --page.stage;
            this->EquipDescribeSlot();
            this->EquipComputeStats();
            return;

        case EquipPage::DescriptionStage:
            this->descriptionTop = Menu::DescriptionHidden;
            page.described = nullptr;
            this->descriptionSlide = 0;
            page.stage = page.previousStage;
            this->beforeFrame = page.savedBeforeFrame;
            page.savedBeforeFrame = nullptr;
            return;

        case EquipPage::RefusedStage:
            this->EquipSelect();
            return;

        default:
            return;
    }
}

// swd3e.exe 0x00445800: the mouse on the equipment page: a click on a slot chooses it (from the list, the list closes
// first); on the list a click on another row chooses it, on the chosen one puts it on (from the slots it opens the
// list); a held left button on the scroll bar (from the slots: opens the list); the description button presses the
// description key; a click on a role's face changes the role; a right click goes back. The refusal closes on any
// click; with the description open only a right click counts.
void Menu::EquipFrame()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    const u32 clicks = this->clicks;
    const auto x = static_cast<u32>(owner.state.pointerX);
    const auto y = static_cast<u32>(owner.state.pointerY);

    auto inside = [](u32 value, u32 low, u32 high)
    {
        return value < high && value > low;
    };

    auto back = [this, clicks]
    {
        if ((clicks & Menu::RightClick) != 0)
        {
            this->EquipCancel();
        }
    };

    if (page.stage == EquipPage::RefusedStage)
    {
        if ((clicks & Menu::AnyClicks) != 0)
        {
            this->EquipSelect();
            return;
        }
    }
    else if (page.stage == EquipPage::DescriptionStage)
    {
        back();
        return;
    }

    if ((clicks & Menu::LeftClicks) != 0 && inside(y, kSlotsTop, kSlotsBottom) && inside(x, kSlotsLeft, kSlotsRight))
    {
        const auto slot = static_cast<i32>((y - kSlotsTop) / kSlotHeight);

        if (page.stage == 1)
        {
            this->EquipCancel();
            page.slot = slot - 1;
            this->EquipDown();
        }
        else if (page.slot != slot)
        {
            page.slot = slot - 1;
            this->EquipDown();
        }

        return;
    }

    const i32 pointerX = owner.state.pointerX;
    const i32 pointerY = owner.state.pointerY;

    if ((clicks & Menu::LeftClicks) != 0 && pointerY < page.listY + kListBottom &&
        pointerY > page.listY - kListTopMargin && pointerX < kListRight && pointerX > page.listX - kListLeftMargin)
    {
        const auto row = static_cast<i32>(static_cast<u32>(pointerY - page.listY + kListTopMargin) / kListRowHeight);

        if (page.stage != 0)
        {
            if (row == page.row)
            {
                this->EquipSelect();
            }
            else
            {
                if (row < page.shown)
                {
                    page.row = row;
                }

                const ItemNode* chosen = ItemAfter(page.row + page.top, page.objects);
                this->description =
                    chosen != nullptr ? ObjectDescription(owner.databases.mapsData, chosen->id) : std::string();
            }
        }
        else
        {
            page.row = row > page.shown ? page.shown : row;
            this->EquipSelect();
        }

        if (page.stage != EquipPage::RefusedStage)
        {
            this->EquipComputeStats();
        }

        return;
    }

    if (owner.controls.Repeating(Button::MouseLeft) && page.count > kRows && inside(x, kBarLeft, kBarRight))
    {
        if (page.stage == 0)
        {
            this->EquipSelect();
            return;
        }

        if (page.stage == 1)
        {
            const MenuScrollBar& bar = this->scrollBar;

            if (pointerY < kBarUpBottom && pointerY > kBarUpTop)
            {
                this->EquipUp();
                return;
            }

            if (pointerY < kBarDownBottom && pointerY > kBarDownTop)
            {
                this->EquipDown();
                return;
            }

            if (pointerY < bar.thumbTop && pointerY > bar.top)
            {
                this->EquipPageUp();
                return;
            }

            if (pointerY < bar.bottom && pointerY > bar.thumbBottom)
            {
                this->EquipPageDown();
                return;
            }
        }
    }

    this->buttonPress = 0;

    if (inside(y, Menu::DescribeTop, Menu::DescribeBottom) && inside(x, Menu::DescribeLeft, Menu::DescribeRight))
    {
        this->buttonPress = Menu::PressedOffset;

        if ((clicks & Menu::LeftClicks) == 0)
        {
            back();
            return;
        }

        owner.input.PressKey(owner.config.keys[static_cast<std::size_t>(Button::F1)]);
    }

    if ((clicks & Menu::LeftClicks) != 0 && page.stage == 0 && pointerY < kTabsBottom && pointerY > kTabsTop)
    {
        bool chosen = false;

        for (std::size_t tab = 0; tab < kTabLeft.size(); ++tab)
        {
            if (pointerX < kTabLeft[tab] + kTabWidth && pointerX > kTabLeft[tab])
            {
                // The tab before it is raised, then Shift steps on to it.
                this->roleTab = static_cast<u16>(static_cast<int>(tab) - 1);
                chosen = true;
            }
        }

        if (chosen)
        {
            this->EquipShift();
            return;
        }
    }

    back();
}

// swd3e.exe 0x004466C0: the equipment page. The description key on the slots or the list opens the description of the
// object (the page's keys held). The page slides in: the role's faces and name, the slots, the list of the slot (the
// row chosen with its picture; "沒有物品" when empty) with its scroll bar, the stats, and for a worn object or a row
// tried in the first nine slots its nine resistances; the description box; the refusal "無法空手戰鬥".
void Menu::EquipDraw()
{
    Game& owner = this->game;
    EquipPage& page = this->equip;
    const auto color = static_cast<Pixel>(owner.painter.MakeColor(Menu::TextRed, Menu::TextGreen, Menu::TextBlue));
    ActState& panel = owner.battleMessages.panelAct;

    if (static_cast<u32>(page.stage) <= 1 &&
        owner.input.IsKeyDown(owner.config.keys[static_cast<std::size_t>(Button::F1)]) != 0)
    {
        if (page.stage == 1)
        {
            page.previousStage = 1;
            page.described = page.firstShown;

            for (int step = 0; step < page.row && page.described != nullptr; ++step)
            {
                page.described = page.described->next.get();
            }
        }
        else
        {
            page.previousStage = 0;
            page.described = this->EquipSlotNode();
        }

        if (page.described != nullptr && page.described->id != ItemNode::Empty)
        {
            this->descriptionSlide = kDescriptionSlide;
            page.stage = EquipPage::DescriptionStage;
            page.savedBeforeFrame = this->beforeFrame;
            this->beforeFrame = nullptr;
        }
    }

    if (page.openedAt == this->frames)
    {
        page.slide = kSlideStart;
        page.listX = kListStartX;
        page.listY = kListStartY;
        page.unk4FCD30 = 0;
        page.unk4FCD5C = page.stage;
    }

    const i32 slideBefore = page.slide;
    page.slide >>= 1;
    this->Move(EquipSlideValue, page.slide, slideBefore, page.slide);
    const int slide = this->Shown(EquipSlideValue, page.slide);
    owner.acts.Run(panel);
    this->face.id = Menu::FaceAct;
    this->face.direction = 0;
    this->face.action = kFirstFaceAction;
    owner.actDrawer.Draw(this->face, kFirstFaceX, kFacesY - slide);
    this->face.action = kFirstFaceAction + 1;
    owner.actDrawer.Draw(this->face, kSecondFaceX, kFacesY - slide);
    this->face.action = kFirstFaceAction + 2;
    owner.actDrawer.Draw(this->face, slide + kThirdFaceX, kFacesY - slide);
    FillBox(
        owner.painter,
        Menu::HelpBoxX,
        Menu::HelpBoxY,
        Menu::HelpBoxWidth,
        Menu::HelpBoxHeight,
        0,
        0,
        Menu::HelpBoxBlue,
        FillMode::Quarter
    );
    DrawWindowFrame(
        owner.painter,
        owner.archive,
        panel.frame,
        Menu::HelpFrameLeft,
        Menu::HelpFrameTop,
        Menu::HelpFrameRight,
        Menu::HelpFrameBottom,
        0,
        Menu::FrameBorder
    );
    this->DrawBox(
        page.listX + slide - kListBoxLeft,
        kStatsBoxY,
        kStatsBoxWidth,
        kStatsBoxHeight,
        kListBoxMode,
        0,
        0,
        0
    );
    FillBox(owner.painter, kSlotsBoxX - slide, kSlotsBoxY, kSlotsBoxWidth, kSlotsBoxHeight, 0, 0, 0, FillMode::Quarter);
    DrawWindowFrame(
        owner.painter,
        owner.archive,
        panel.frame,
        kSlotsFrameLeft - slide,
        kSlotsFrameTop,
        kSlotsFrameRight - slide,
        kSlotsFrameBottom,
        0,
        Menu::FrameBorder
    );
    this->EquipDrawSlots(kSlotsFrameLeft, kSlotsFrameTop, slide, kSlotsWidth, page.slot);
    const ItemNode* shownObject = this->EquipSlotNode();
    owner.acts.Run(panel);
    this->DrawBox(
        page.listX + slide - kListBoxLeft,
        page.listY - kListBoxUp,
        kListBoxWidth,
        kListBoxHeight,
        kListBoxMode,
        0,
        0,
        0
    );
    this->gauge.id = 0;

    if (page.objects == nullptr)
    {
        owner.largeFont
            .DrawText(owner.drawSurface, slide + page.listX, page.listY, kNoObjects, color, Menu::PanelStyle);
    }
    else
    {
        const ItemNode* node = page.firstShown;

        for (int row = 0, offset = 0; row < page.shown && node != nullptr;
             ++row, offset += kListRowHeight, node = node->next.get())
        {
            owner.largeFont.SetBackground(TextFont::NoBackground);
            Pixel rowColor = color;
            const bool open = page.stage == 1 || (page.stage == EquipPage::DescriptionStage && page.previousStage == 1);

            if (page.stage != 1)
            {
                owner.painter.TintPixels(std::span<u16>(&rowColor, 1), kDim, kDim, kDim);
            }

            if ((page.stage == 1 || page.stage == EquipPage::DescriptionStage) && row == page.row)
            {
                if (open)
                {
                    rowColor = color;

                    if (page.stage != 1)
                    {
                        owner.painter.TintPixels(std::span<u16>(&rowColor, 1), kDim, kDim, kDim);
                    }
                }

                if (node->id != ItemNode::Empty)
                {
                    if (node->record.data.act != 0)
                    {
                        this->gauge.action = Menu::PictureAction;
                        this->gauge.id = node->record.data.act;
                        this->gauge.direction = 0;
                    }

                    shownObject = node;
                    this->buttonAct.id = Menu::FaceAct;
                    this->buttonAct.action = Menu::ButtonAction;
                    owner.actDrawer
                        .Draw(this->buttonAct, this->buttonPress + Menu::ButtonX, this->buttonPress + Menu::ButtonY);
                }
            }

            const std::string text =
                node->id == ItemNode::Empty
                    ? WinFormat(kEmptyFormat, {Big5(ItemNode::EmptyName)})
                    : WinFormat(kRowFormat, {ObjectName(node->record), node->count + node->pending});
            owner.mediumFont.DrawText(
                owner.drawSurface,
                page.listX + slide - kRowTextLeft,
                page.listY + offset - kRowTextUp,
                text,
                rowColor,
                Menu::PanelStyle
            );

            if (row == page.row && open)
            {
                FillBox(
                    owner.painter,
                    page.listX + slide - kRowHighlightLeft,
                    page.listY + offset - kRowHighlightUp,
                    kRowHighlightWidth,
                    kRowHighlightHeight,
                    Menu::HighlightRed,
                    Menu::HighlightGreen,
                    0,
                    FillMode::Gradient
                );
            }
        }
    }

    if (page.count > page.shown)
    {
        int arrows = 0;

        if ((page.scrollArrows & Menu::ScrollUpMask) != 0)
        {
            page.scrollArrows = static_cast<u16>(
                (page.scrollArrows & ~Menu::ScrollUpMask) | ((page.scrollArrows & Menu::ScrollUpMask) - 1)
            );
            arrows = 1;
        }

        if ((page.scrollArrows & Menu::ScrollDownMask) != 0)
        {
            const int down = (page.scrollArrows & Menu::ScrollDownMask) >> Menu::ScrollNibbleShift;
            arrows |= 2;
            page.scrollArrows =
                static_cast<u16>((page.scrollArrows & ~Menu::ScrollDownMask) | ((down - 1) << Menu::ScrollNibbleShift));
        }

        const auto count = static_cast<double>(page.count);
        const auto to = static_cast<float>(static_cast<double>(page.shown + page.top) / count);
        const auto from = static_cast<float>(static_cast<double>(page.top) / count);
        this->DrawScrollBar(
            page.listX + slide + kBarOffsetX,
            page.listY - kBarUp,
            kBarHeight,
            arrows,
            from,
            to,
            this->scrollBar
        );
    }

    this->EquipDrawStats(page.slot, this->roleTab);

    if (page.count > kRows)
    {
        const auto count = static_cast<double>(page.count);
        const auto to = static_cast<float>(static_cast<double>(page.shown + page.top) / count);
        const auto from = static_cast<float>(static_cast<double>(page.top) / count);
        this->DrawScrollBar(
            page.listX + slide + kSecondBarOffsetX,
            page.listY + kSecondBarDown,
            kSecondBarHeight,
            0,
            from,
            to,
            this->secondScrollBar
        );
    }

    if (shownObject != nullptr && shownObject->id != ItemNode::Empty)
    {
        owner.mediumFont.SetClip(Menu::HelpClipX, Menu::HelpClipY, Menu::HelpClipWidth, Menu::HelpClipHeight);
        owner.mediumFont
            .DrawText(owner.drawSurface, Menu::HelpTextX, Menu::HelpTextY, this->description, color, Menu::PanelStyle);
        owner.mediumFont.SetClip(0, 0, Display::Width, Display::Height);
    }

    if (page.described != nullptr)
    {
        this->DrawDescriptionBox(page.described->record.description.value_or(std::string()));
    }

    if (page.stage == EquipPage::RefusedStage)
    {
        this->DrawBox(kRefusedX, kRefusedY, kRefusedWidth, kRefusedHeight, kListBoxMode, 0, 0, 0);
        owner.largeFont.DrawText(owner.drawSurface, kRefusedX, kRefusedY, kBareHanded, color, Menu::PanelStyle);
    }
}

// swd3e.exe 0x004474D0: the eleven slots of the role chosen ("%-7s%-12s": the slot's name and the object; the slot
// chosen highlighted, the others darker on the list) with the slot pictures of act 0x232A action 0xD
void Menu::EquipDrawSlots(int x, int y, int slide, int width, int chosen)
{
    Game& owner = this->game;
    const EquipPage& page = this->equip;
    const auto color = static_cast<Pixel>(owner.painter.MakeColor(Menu::TextRed, Menu::TextGreen, Menu::TextBlue));
    int rowY = y + kSlotRowDown;

    for (int slot = 0; slot <= static_cast<int>(Party::LastEquipmentSlot); ++slot, rowY += kSlotRowHeight)
    {
        int shift = 0;
        Pixel rowColor = color;
        const ItemNode* worn =
            owner.party.equipment[static_cast<std::size_t>(Party::SlotsPerRole * this->TabRole() + slot)].get();
        bool tint = page.stage > 0;

        if (chosen == slot)
        {
            shift = -1;

            if (page.stage == 0)
            {
                if (worn == nullptr || worn->id == ItemNode::Empty)
                {
                    tint = false;
                }
                else
                {
                    this->buttonAct.id = Menu::FaceAct;
                    this->buttonAct.action = Menu::ButtonAction;
                    owner.actDrawer
                        .Draw(this->buttonAct, this->buttonPress + Menu::ButtonX, this->buttonPress + Menu::ButtonY);
                }
            }
        }

        if (tint)
        {
            owner.painter.TintPixels(std::span<u16>(&rowColor, 1), kDim, kDim, kDim);
        }

        const std::string text = WinFormat(
            kSlotFormat,
            {Big5(kSlotNames[static_cast<std::size_t>(slot)]),
             worn != nullptr ? ObjectName(worn->record) : std::string()}
        );
        owner.largeFont.DrawText(
            owner.drawSurface,
            shift - slide + x + kSlotTextX,
            rowY + kSlotTextDown,
            text,
            rowColor,
            Menu::PanelStyle
        );

        if (chosen == slot)
        {
            FillBox(
                owner.painter,
                x - slide - kSlotTextX,
                rowY,
                width - kSlotHighlightNarrow,
                Menu::HighlightHeight,
                Menu::HighlightRed,
                Menu::HighlightGreen,
                0,
                FillMode::Gradient
            );
        }
    }

    this->gauge.id = Menu::FaceAct;
    this->gauge.action = kSlotPicturesAction;
    owner.acts.Run(this->gauge);

    for (std::size_t picture = 0; picture < kSlotPictureY.size(); ++picture)
    {
        this->EquipDrawPicture(
            this->gauge.frame,
            static_cast<u16>(picture),
            x - slide + kSlotPictureX,
            y + kSlotPictureY[picture]
        );
    }

    this->gauge.id = 0;
    this->gauge.action = Menu::PictureAction;
}

// swd3e.exe 0x00447010: the attack, defence and agility of the role of tab `tab` (with their equipment bonuses), each
// also over the faces; where the object tried changes one, an arrow and the new value; then the slot's extra figure (a
// weapon's skill and its share, a magic's growth, a guard's recognition)
void Menu::EquipDrawStats(int slot, int tab)
{
    Game& owner = this->game;
    const EquipPage& page = this->equip;
    const int role = this->VisibleRole(tab);
    const EquipStats& now = page.stats[static_cast<std::size_t>(std::clamp(role, 0, Party::Roles - 1))];
    const EquipStats& tried = page.stats[kTriedStats];
    const auto color = static_cast<Pixel>(owner.painter.MakeColor(Menu::TextRed, Menu::TextGreen, Menu::TextBlue));
    const int slide = this->Shown(EquipSlideValue, page.slide);

    auto line = [&](std::u8string_view label, int value, int changed, int lineY, int topX)
    {
        owner.mediumFont.DrawText(
            owner.drawSurface,
            slide + kStatsX,
            lineY,
            WinFormat(kStatFormat, {label, value}),
            color,
            Menu::PanelStyle
        );
        owner.largeFont.DrawText(
            owner.drawSurface,
            topX,
            kFacesY - slide,
            WinFormat(kNumberFormat, {value}),
            static_cast<Pixel>(owner.textColors.primary[kTopColor]),
            Menu::PanelStyle
        );

        if (value == changed)
        {
            return;
        }

        owner.actDrawer
            .DrawPicture(value - changed > 0 ? Menu::DownArrowAct : Menu::UpArrowAct, 0, slide + kArrowX, lineY);
        owner.mediumFont.DrawText(
            owner.drawSurface,
            slide + kNewValueX,
            lineY,
            WinFormat(kNewValueFormat, {changed}),
            color,
            Menu::PanelStyle
        );
    };

    line(
        kAttackLabel,
        now[kAttackStat] + now[kAttackBonusStat],
        tried[kAttackBonusStat] + tried[kAttackStat],
        kAttackY,
        kAttackTopX
    );
    line(
        kDefenseLabel,
        now[kDefenseBonusStat] + now[kDefenseStat],
        tried[kDefenseStat] + tried[kDefenseBonusStat],
        kDefenseY,
        kDefenseTopX
    );
    line(kAgilityLabel, now[kAgilityStat], tried[kAgilityStat], kAgilityY, slide + kAgilityTopX);

    if (slot == static_cast<int>(Party::WeaponSlot))
    {
        if (tried[kPercentStat] != -1)
        {
            owner.mediumFont.DrawText(
                owner.drawSurface,
                slide + kStatsX,
                kExtraY,
                WinFormat(
                    kSkillFormat,
                    {kSkillLabel,
                     static_cast<i32>(static_cast<u16>(tried[kPercentStat])),
                     static_cast<i32>(static_cast<u16>(tried[kShareStat]))}
                ),
                color,
                Menu::PanelStyle
            );
        }

        return;
    }

    if ((slot == static_cast<int>(Party::FirstAccessorySlot) || slot == static_cast<int>(Party::SecondAccessorySlot)) &&
        tried[kProficiencyStat] != -1)
    {
        const auto value = static_cast<u32>(tried[kProficiencyStat]);
        owner.mediumFont.DrawText(
            owner.drawSurface,
            slide + kStatsX,
            kExtraY,
            WinFormat(
                kGrowthFormat,
                {kGrowthLabel, static_cast<i32>(value & kWordMask), static_cast<i32>(value >> kWordShift)}
            ),
            color,
            Menu::PanelStyle
        );
    }

    if ((slot == static_cast<int>(Party::FirstGuardSlot) || slot == static_cast<int>(Party::SecondGuardSlot)) &&
        tried[kFameStat] != -1)
    {
        owner.mediumFont.DrawText(
            owner.drawSurface,
            slide + kStatsX,
            kExtraY,
            WinFormat(kPercentFormat, {kKnownLabel, kFamePercent * tried[kFameStat]}),
            color,
            Menu::PanelStyle
        );
    }
}

// swd3e.exe 0x004415A0: the description box sliding up (Menu::descriptionSlide positive) or down from under the screen
// to its place and the text in it, while it moves or stays up
void Menu::DrawDescriptionBox(std::string_view text)
{
    Game& owner = this->game;

    if (this->descriptionSlide == 0 && this->descriptionTop != kDescriptionUp)
    {
        return;
    }

    const i32 topBefore = this->descriptionTop;
    const int half = this->descriptionSlide >> 1;
    this->descriptionSlide = half;
    int top = this->descriptionTop - half;
    this->descriptionTop = top;

    if (half <= 0)
    {
        if (top > Menu::DescriptionHidden)
        {
            top = Menu::DescriptionHidden;
            this->descriptionTop = top;
            this->descriptionSlide = 0;
        }
    }
    else if (top < kDescriptionUp)
    {
        top = kDescriptionUp;
        this->descriptionTop = top;
        this->descriptionSlide = 0;
    }

    this->Move(DescriptionTopValue, this->descriptionTop, topBefore, this->descriptionTop);
    top = this->Shown(DescriptionTopValue, this->descriptionTop);
    FillBox(
        owner.painter,
        kDescriptionBoxX,
        top - kDescriptionBoxUp,
        kDescriptionBoxWidth,
        kDescriptionBoxBottom - top,
        0,
        0,
        0,
        FillMode::Eighth
    );
    DrawWindowFrame(
        owner.painter,
        owner.archive,
        owner.battleMessages.panelAct.frame,
        kDescriptionTextX,
        top,
        kDescriptionFrameRight,
        kDescriptionFrameBottom,
        0,
        Menu::FrameBorder
    );
    owner.DrawWrappedText(text, kDescriptionTextX, top, Menu::DescriptionLines, Menu::DescriptionWidth);
}

// swd3e.exe 0x00447880: picture `picture` of `file` at (x, y), opaque, as ActDrawer::DrawPicture (the original also
// keeps the picture's record at 0x004FCD60, never read)
void Menu::EquipDrawPicture(u16 file, u16 picture, int x, int y)
{
    this->game.actDrawer.DrawPicture(file, picture, x, y);
}

}  // namespace swd3e
