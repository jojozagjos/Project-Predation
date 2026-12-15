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
    static constexpr int kWide = 1024;
    static constexpr int kHigh = 608;

    enum class Page : uint8_t
    {
        Contracts,
        Leads,
        Debrief,
        Cargo,
        // The crew's ship as she is: all she can do, her refits and what is in her slots; and her modules, put in the slot picked on a
        // picture of her (its row the slot, its scroll the module); and the crew's own record.
        Ship,
        Fitting,
        Record,
        // An outpost's: the armoury's stock and more of it bought; the ship's refits, fitted (Phase 8); every ship, one bought or one of
        // theirs taken out; modules for a ship's slots, bought; and the ship's paint (its row the part painted).
        Stores,
        Refit,
        Suit, // parts for the crew's suits
        Yard,
        Modules,
        Paint,
        // What is worked aboard, on the benches' own screens: a Workshop's, what it makes out of samples (Recipes); a Laboratory's, a
        // sample of each kind analysed.
        Make,
        Analyse,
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
            Accept, // value: the contract taken on
            Make,   // value: which of the Recipes is made
            Study,  // value: which of the samples is analysed
            GiveUp, // value: a contract taken on, given up
            Sell,   // the hold sold (at an outpost)
            Buy,    // value: a good (ArmouryRules::Goods), a pack of it bought into the armoury (at an outpost)
            Fit,    // value: an upgrade (ArmouryRules::Upgrades), its next tier fitted (at an outpost)
            BuySuit,   // value: a part for the suits (ArmouryRules::SuitThings) bought (at an outpost)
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
    // asks for, what it pays in kind and the term its bonus is for; how a mission came out; somebody by their number.
    struct Words
    {
        std::function<std::string(uint64_t, int, int)> area;
        std::function<std::string(uint64_t, int)> world;
        std::function<std::string(const std::string&)> wanted;
        std::function<std::string(const std::string&)> thingName;
        std::function<std::string(const std::string&)> term;
        // Its hazard class (Difficulty::Rate): the number, which is all the Company says.
        std::function<int(uint64_t, int, int)> risk;
        std::function<std::string(const std::string&, bool)> result;
        std::function<std::string(int)> player;
        // An outpost by its area's key (CampaignState::standing).
        std::function<std::string(const std::string&)> outpostName;
        // How many contracts may be taken on at once now.
        int atOnce = 1;
        // The hold's: what each thing in it is called, what it is used for, what a unit of it fetches, and whether it is sold here (an
        // outpost's stores).
        std::function<std::string(const std::string&)> resourceName;
        std::function<std::string(const std::string&)> resourceUse;
        std::function<int(const std::string&)> resourceValue;
        // Where a sample is found, once it has been analysed.
        std::function<std::string(const std::string&)> foundOn;
        std::function<bool()> canSell;
        // The armoury's (Phase 8): what a thing in it is called (an item's key, or a weapon's rounds), and the outpost the ship stands
        // at (CampaignState::RegionKey; empty: none, so nothing is bought or fitted).
        std::function<std::string(const std::string&)> stockName;
        std::function<std::string(const std::string&)> stockBlurb;
        std::string outpost;
        // Where in the crew's ship each of her slots is, in her own frame.
        std::vector<glm::vec3> slots;
        // What a page shows turning beside its words, by what it is ("good:medkit", "upgrade:plating:2", "ship:lantern", "slots": the
        // crew's ship from above, to point her slots out on: none, nothing); and the seconds on the clock, which turn it.
        std::function<const ScreenModel*(const std::string&)> picture;
        double seconds = 0.0;
    };
    // What a Workshop's bench makes (Phase 8's Fabricator): so many of one of the armoury's things out of so many samples, from a tier on.
    struct Recipe
    {
        const char* stock;
        int count;
        const char* resource;
        int uses;
        int tier;
    };
    static const std::vector<Recipe>& Recipes();
    // The rules the stores and the refit pages show (none: they are empty).
    void SetArmoury(const ArmouryRules* rules) { m_armoury = rules; }
    static constexpr int kModuleStride = 32;
    // The paints a yard has (linear), and the parts of a ship they go on: her hull, her trim, her accents.
    static constexpr int kPaintStride = 64;
    static const std::array<glm::vec3, 32> kPaints;
    static constexpr int kSoldPaints = 24; // the yards'; the rest are milestones' (Firsts::PaintOpen)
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
        int64_t price = 0;
        int slots = 0;
        std::string trait;  // what she is best or worst at
        float pace = 1.0f;  // how many times as long everything takes her
        int FlightMinutes(int drive) const; // from one planet to the next, at a drive tier, about
    };
    void SetYard(std::vector<YardShip> ships) { m_yard = std::move(ships); }
    // Every kind of sample there is (ResourceDef's keys), for the Laboratory's page.
    void SetSamples(std::vector<std::string> samples) { m_samples = std::move(samples); }
    const std::vector<YardShip>& Yard() const { return m_yard; }
    // How many slots the crew's ship has.
    int Slots(const CampaignState& campaign) const;
    const YardShip* Flown(const CampaignState& campaign) const;
    // Which of its pages it shows, and what it calls itself along its top: the ship's own, or an outpost's workshop out on its landing
    // field with only the stores and the refit (you, 2026-11-29: upgrades at the outpost, outside the ship; FIX 769). All, by default.
    void SetPages(std::vector<Page> pages, std::string title);
    const std::vector<Page>& Pages() const { return m_pages; }

    // The page drawn; `hover` is a point on the picture under the pointer (none: below nought), lit where it is over a button.
    void Draw(ScreenCanvas& canvas, const CampaignState& campaign, const View& view, const Words& words, int hoverX = -1, int hoverY = -1);
    // Its screen with nobody at it: what it is, and nothing else, so nothing on it moves.
    void DrawIdle(ScreenCanvas& canvas);
    // What a click at a point on the picture presses, from the buttons as last drawn.
    Press Hit(int x, int y) const;
    // Whether what the page shows turning was still being made ready when it was last drawn: worth drawing again at once.
    bool PictureComing() const { return m_pictureComing; }
    // Whether what it last drew moves: something turning on it, or a figure just changed still lit.
    bool Moving() const { return m_moving; }

    // The rows of a page, in the order it lists them: contracts taken on, then those on offer; the leads; the log, newest
    // first; what is in the hold. (The debrief has none.)
    static std::vector<const CampaignState::Contract*> ContractRows(const CampaignState& campaign);
    static std::vector<const CampaignState::LogEntry*> LeadRows(const CampaignState& campaign);
    static std::vector<std::pair<std::string, int>> CargoRows(const CampaignState& campaign);
    int RowCount(const CampaignState& campaign, Page page) const;
    // How many rows show at once.
    static constexpr int kRows = 9;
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
    std::vector<std::string> m_samples;
    std::vector<Page> m_pages{Page::Contracts, Page::Leads, Page::Debrief, Page::Cargo, Page::Ship, Page::Fitting, Page::Record};
    std::string m_title = "SHIP TERMINAL";
};

} // namespace pred
