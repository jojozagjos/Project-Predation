#pragma once

#include "Game/Campaign/Armoury.h"
#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/ScreenModel.h"
#include "Game/World/ScreenCanvas.h"
#include <glm/vec3.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace pred
{

// The ship's terminal (Phase 4): a screen on the ops room's wall where the crew picks contracts and reads the ship's log -- its
// leads, its entries, the last expedition's debrief. Worked up close with the pointer (the camera brought to it, as a site's
// devices are); everybody else sees the same page on the wall from across the room, since what it shows is the campaign and a
// page, a row and a scroll the host keeps for everybody.
//
// Drawn on the CPU into a picture (ScreenCanvas) the size of its texture; a click is a point on that picture, answered from the
// buttons as last drawn. Nothing here needs the engine.
class ShipTerminal
{
public:
    static constexpr int kWide = 768;
    static constexpr int kHigh = 456;

    enum class Page : uint8_t
    {
        Contracts,
        Leads,
        Debrief,
        Cargo,
        // The armoury's stock, and more of it bought at an outpost; the ship's upgrades, fitted at one (Phase 8).
        Stores,
        Refit,
        // The ship yard (an outpost's workshop): every ship, one bought or one of theirs taken out; the modules, bought and put in the
        // slot picked on a picture of the ship (its row the slot, its scroll the module); and the ship's paint (its row the part painted).
        Yard,
        Fitting,
        Paint,
        Count
    };
    // What everybody sees: the page, its row picked out, and how far down its list is scrolled.
    struct View
    {
        Page page = Page::Contracts;
        int selected = 0;
        int scroll = 0;
        bool operator==(const View&) const = default;
    };
    // What a click on it asks for.
    struct Press
    {
        enum class Kind : uint8_t
        {
            None,
            Page,   // value: the page
            Select, // value: the row
            Scroll, // value: -1 up, 1 down
            Accept, // value: the contract taken on (and its course plotted)
            Plot,   // value: a contract's id: its course plotted
            GiveUp, // value: a contract taken on, given up
            Sell,   // the hold sold (at an outpost)
            Buy,    // value: a good (ArmouryRules::Goods), a pack of it bought into the armoury (at an outpost)
            Fit,    // value: an upgrade (ArmouryRules::Upgrades), its next tier fitted (at an outpost)
            Study,  // value: a row of the hold: one of that sample studied (research: anywhere)
            Make,   // value: a row of the hold: one of that sample made into supplies (the Fabricator upgrade)
            TakeShip,  // value: a row of the yard: that ship bought, or one of theirs already taken out instead (at an outpost)
            Module,    // value: a module (ArmouryRules::Modules) picked out of the list on the FITTING page
            BuyModule, // value: a module bought (at an outpost)
            Install,   // value: a slot * kModuleStride + a module of theirs: put in that slot (at an outpost)
            Remove,    // value: a slot: what is in it taken out (at an outpost)
            Paint      // value: a part painted * kPaintStride + a colour (kPaints): that part painted that (at an outpost)
        };
        Kind kind = Kind::None;
        int value = 0;
    };
    // How what it shows is put into words: a place by its system, body and area; a world by its system and body; what a contract
    // asks for and the scan's read of its area; how a mission came out; somebody by their number; and whether a course is plotted
    // to an area now.
    struct Words
    {
        std::function<std::string(uint64_t, int, int)> area;
        std::function<std::string(uint64_t, int)> world;
        std::function<std::string(const std::string&)> wanted;
        std::function<std::string(uint64_t, int, int)> read;
        // How hard it looks (Difficulty): its rating, and the reasons.
        std::function<std::string(uint64_t, int, int)> difficulty;
        std::function<std::vector<std::string>(uint64_t, int, int)> difficultyWhy;
        std::function<std::string(const std::string&, bool)> result;
        std::function<std::string(int)> player;
        std::function<bool(uint64_t, int, int)> plotted;
        // How many contracts may be taken on at once now.
        int atOnce = 1;
        // The hold's: what each thing in it is called, what a unit of it fetches, and whether it can be sold here (at an outpost).
        std::function<std::string(const std::string&)> resourceName;
        std::function<int(const std::string&)> resourceValue;
        std::function<bool()> canSell;
        // The armoury's (Phase 8): what a thing in it is called (an item's key, or a weapon's rounds), and the outpost the ship stands
        // at (CampaignState::RegionKey; empty: none, so nothing is bought or fitted).
        std::function<std::string(const std::string&)> stockName;
        std::string outpost;
        // Where in the crew's ship each of her slots is, in her own frame.
        std::vector<glm::vec3> slots;
        // What a page shows turning beside its words, by what it is ("good:medkit", "upgrade:plating:2", "ship:lantern", "slots": the
        // crew's ship from above, to point her slots out on: none, nothing); and the seconds on the clock, which turn it.
        std::function<const ScreenModel*(const std::string&)> picture;
        double seconds = 0.0;
    };
    // What the Fabricator (Phase 8) makes out of one of a sample, with its tier: the armoury's key and how many (false: nothing yet).
    static bool Fabricates(const std::string& resource, int tier, std::string& stock, int& count);
    // The rules the stores and the refit pages show (none: they are empty).
    void SetArmoury(const ArmouryRules* rules) { m_armoury = rules; }
    static constexpr int kModuleStride = 32;
    // The paints a yard has (linear), and the parts of a ship they go on: her hull, her trim, her accents.
    static constexpr int kPaintStride = 64;
    static const std::array<glm::vec3, 24> kPaints;
    static constexpr int kPainted = 3;
    static glm::vec3& PaintOf(CampaignState::Colors& colors, int part);
    // What a level of an upgrade comes to for the crew, in a few words (ArmouryRules::Level); empty for one a module does not raise.
    static std::string Does(const std::string& upgrade, int level);
    // A ship the yard sells (ShipKind, which is the world's): what it is, what it costs new, and how many slots she has -- the crew's
    // own among them, which is how the FITTING page knows hers.
    struct YardShip
    {
        std::string id;
        std::string name;
        std::string maker;
        std::string summary;
        int64_t price = 0;
        int slots = 0;
    };
    void SetYard(std::vector<YardShip> ships) { m_yard = std::move(ships); }
    const std::vector<YardShip>& Yard() const { return m_yard; }
    // How many slots the crew's ship has.
    int Slots(const CampaignState& campaign) const;
    // Which of its pages it shows, and what it calls itself along its top: the ship's own, or an outpost's workshop out on its landing
    // field with only the stores and the refit (you, 2026-11-29: upgrades at the outpost, outside the ship; FIX 769). All, by default.
    void SetPages(std::vector<Page> pages, std::string title);
    const std::vector<Page>& Pages() const { return m_pages; }

    // The page drawn; `hover` is a point on the picture under the pointer (none: below nought), lit where it is over a button.
    void Draw(ScreenCanvas& canvas, const CampaignState& campaign, const View& view, const Words& words, int hoverX = -1, int hoverY = -1);
    // What a click at a point on the picture presses, from the buttons as last drawn.
    Press Hit(int x, int y) const;
    // Whether what the page shows turning was still being made ready when it was last drawn: worth drawing again at once.
    bool PictureComing() const { return m_pictureComing; }
    // Whether what it last drew moves: something turning on it, or a figure just changed still lit.
    bool Moving() const { return m_moving; }

    // The rows of a page, in the order it lists them: contracts open first, then the last few done; the leads; the log, newest
    // first; what is in the hold. (The debrief has none.)
    static std::vector<const CampaignState::Contract*> ContractRows(const CampaignState& campaign);
    static std::vector<const CampaignState::LogEntry*> LeadRows(const CampaignState& campaign);
    static std::vector<std::pair<std::string, int>> CargoRows(const CampaignState& campaign);
    int RowCount(const CampaignState& campaign, Page page) const;
    // How many rows show at once.
    static constexpr int kRows = 8;
    // A view kept inside its page's rows.
    View Clamped(const CampaignState& campaign, View view) const;

private:
    struct Button
    {
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        Press press;
    };
    std::vector<Button> m_buttons;
    bool m_pictureComing = false;
    bool m_moving = false;
    // What is turning on it, and since when it has been: another thing begins from the same side, and comes in rather than snapping to it.
    std::string m_pictured;
    double m_picturedAt = -1.0;
    // What the crew's ship can do, as it last read, and when that changed: lit for a moment.
    std::array<std::string, 5> m_figures;
    std::array<double, 5> m_figuresAt{-10.0, -10.0, -10.0, -10.0, -10.0};
    const ArmouryRules* m_armoury = nullptr;
    std::vector<YardShip> m_yard;
    std::vector<Page> m_pages{Page::Contracts, Page::Leads, Page::Debrief, Page::Cargo, Page::Stores, Page::Refit};
    std::string m_title = "SHIP TERMINAL";
};

} // namespace pred
