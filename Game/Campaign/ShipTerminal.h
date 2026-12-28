#pragma once

#include "Game/Campaign/Armoury.h"
#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/ScreenModel.h"
#include "Game/World/ScreenCanvas.h"
#include <glm/vec3.hpp>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
// The ship's terminal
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
        Ship,
        Fitting,
        Record,
        // An outpost's
        Stores,
        Refit,
        Suit, // parts for the crew's suits
        Guns, // and fittings for their guns
        Yard,
        Modules,
        Paint,
        // What is worked aboard, on the benches' own screens
        Make,
        Analyse,
        Count
    };
    // What everybody sees
    struct View
    {
        Page page = Page::Contracts;
        int selected = 0;
        int scroll = 0;
        int count = 1; // how many are bought at once
        bool operator==(const View&) const = default;
    };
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
            Buy,
            Fit,
            BuySuit,
            BuyGun, // value: one of ArmouryRules::GunThings
            TakeShip,  // value: a row of the yard
            Module,
            BuyModule, // value: a module bought (at an outpost)
            Install,
            Remove,    // value: a slot
            Paint, // value: a part and its colour (PaintPress)
            PaintDefault, // every part back to the colours the ship came in
            Search,       // the stores' search box
            Scroll,       // value: the first row shown
            Amount        // value: how many are bought at once
        };
        Kind kind = Kind::None;
        int value = 0;
    };
    // How what it shows is put into words
    struct Words
    {
        std::function<std::string(uint64_t, int, int)> area;
        std::function<std::string(uint64_t, int)> world;
        std::function<std::string(const std::string&)> wanted;
        std::function<std::string(const std::string&)> thingName;
        std::function<std::string(const std::string&)> term;
        // Its hazard class (Difficulty::Rate)
        std::function<int(uint64_t, int, int)> risk;
        // What the place is like, a few words each
        std::function<std::vector<std::pair<std::string, std::string>>(uint64_t, int, int)> facts;
        std::function<std::string(const std::string&, bool)> result;
        std::function<std::string(int)> player;
        // How many contracts may be taken on at once now
        int atOnce = 1;
        // The hold's
        std::function<std::string(const std::string&)> resourceName;
        std::function<std::string(const std::string&)> resourceUse;
        std::function<int(const std::string&)> resourceValue;
        // Where a sample is found, once it has been analysed
        std::function<std::string(const std::string&)> foundOn;
        std::function<bool()> canSell;
        // The armoury's
        std::function<std::string(const std::string&)> stockName;
        std::function<std::string(const std::string&)> stockBlurb;
        std::string outpost;
        // Where in the crew's ship each of her slots is, in her own frame
        std::vector<glm::vec3> slots;
        std::function<const ScreenModel*(const std::string&)> picture;
        // How far off a world is, and about how long the ship takes to it
        std::function<std::pair<std::string, std::string>(uint64_t, int)> journey;
        double seconds = 0.0;
    };
    // What a Workshop's bench makes
    struct Recipe
    {
        const char* stock;
        int count;
        const char* resource;
        int uses;
        int tier;
    };
    static const std::vector<Recipe>& Recipes();
    // The rules the stores and the refit pages show
    void SetArmoury(const ArmouryRules* rules) { m_armoury = rules; }
    static constexpr int kModuleStride = 32;
    // A page's rows under their headings: an item's index, or -1 - n for heading n
    std::vector<int> Entries(const CampaignState& campaign, Page page, std::vector<std::string>* headings = nullptr) const;
    // The paints a yard has (linear), and the parts of a ship they go on
    // A part and a colour as one press
    static int PaintPress(int part, const glm::vec3& linear);
    static int PaintedPart(int press) { return press >> 24; }
    static glm::vec3 PaintedColour(int press);
    static const std::array<glm::vec3, 24> kPaints;
    static constexpr int kPainted = 5; // the ship's hull, trim and accents, the shuttle's hull and trim
    static glm::vec3& PaintOf(CampaignState::Colors& colors, int part);
    // Past the painted parts, the pattern they lie in
    static constexpr int kPattern = 5;
    static void PutPaint(CampaignState::Colors& colors, int press);
    // What a level of an upgrade comes to for the crew, in a few words (ArmouryRules::Level)
    static std::string Does(const std::string& upgrade, int level);
    // A ship the yard sells
    struct YardShip
    {
        std::string id;
        std::string name;
        std::string maker;
        int64_t price = 0;
        int slots = 0;
        std::string trait;  // what she is best or worst at
        float pace = 1.0f;  // how many times as long everything takes her
        int FlightMinutes(int drive) const;
    };
    void SetYard(std::vector<YardShip> ships) { m_yard = std::move(ships); }
    // Every kind of sample there is (ResourceDef's keys), for the Laboratory's page
    void SetSamples(std::vector<std::string> samples) { m_samples = std::move(samples); }
    // The stores' search: only goods whose name or heading holds it are listed
    void SetSearch(std::string text, bool typing);
    const std::string& Search() const { return m_search; }
    static constexpr size_t kSearchLetters = 16;
    // What the stores call a good, for its search
    void SetNames(std::function<std::string(const std::string&)> nameOf) { m_nameOf = std::move(nameOf); }
    const std::vector<YardShip>& Yard() const { return m_yard; }
    int Slots(const CampaignState& campaign) const;
    const YardShip* Flown(const CampaignState& campaign) const;
    // Which of its pages it shows, and what it calls itself along its top
    void SetPages(std::vector<Page> pages, std::string title);

    // The page drawn
    void Draw(ScreenCanvas& canvas, const CampaignState& campaign, const View& view, const Words& words, int hoverX = -1, int hoverY = -1);
    // Its screen with nobody at it
    void DrawIdle(ScreenCanvas& canvas, const std::string& under = "");
    // What a click at a point on the picture presses, from the buttons as last drawn
    Press Hit(int x, int y) const;
    // What a turn of the wheel presses: the list moved along, or over the tabs the next page
    Press WheelPress(const CampaignState& campaign, const View& view, int hoverY, bool up) const;
    // The list's scroll bar taken hold of at a point, and dragged to a height
    bool GrabBar(int x, int y);
    Press DragBar(int y) const;
    // Whether what the page shows turning was still being made ready when it was last drawn
    bool PictureComing() const { return m_pictureComing; }
    // Whether what it last drew moves
    bool Moving() const { return m_moving; }

    // The rows of a page, in the order it lists them
    static std::vector<const CampaignState::Contract*> ContractRows(const CampaignState& campaign);
    static std::vector<const CampaignState::LogEntry*> LeadRows(const CampaignState& campaign);
    static std::vector<std::pair<std::string, int>> CargoRows(const CampaignState& campaign);
    int RowCount(const CampaignState& campaign, Page page) const;
    // How many rows show at once
    static constexpr int kRows = 9;
    static constexpr int kMostAtOnce = 20;
    // A view kept inside its page's rows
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
    // The scroll bar as last drawn, and where on it it is held
    struct Bar
    {
        int x0 = 0;
        int x1 = 0;
        int y0 = 0;
        int y1 = 0;
        int rows = 0; // 0 for none
        int at = 0;   // its thumb's top
        int thumb = 0;
    };
    Bar m_bar;
    int m_held = 0;
    // The colour wheel and its brightness, where it was last drawn
    struct Wheel
    {
        bool shown = false;
        int part = 0;
        glm::vec3 hsv{0.0f};
    };
    Wheel m_wheel;
    bool m_pictureComing = false;
    bool m_moving = false;
    // What is turning on it, and since when it has been
    std::map<std::string, double> m_pictured;
    // What the crew's ship can do, as it last read, and when that changed
    std::array<std::string, 5> m_figures;
    std::array<double, 5> m_figuresAt{-10.0, -10.0, -10.0, -10.0, -10.0};
    const ArmouryRules* m_armoury = nullptr;
    std::vector<YardShip> m_yard;
    std::vector<std::string> m_samples;
    std::string m_search;
    bool m_typing = false;
    std::function<std::string(const std::string&)> m_nameOf;
    std::vector<Page> m_pages{Page::Contracts, Page::Leads, Page::Debrief, Page::Cargo, Page::Ship, Page::Fitting, Page::Record};
    std::string m_title = "SHIP TERMINAL";
};

} // namespace pred
