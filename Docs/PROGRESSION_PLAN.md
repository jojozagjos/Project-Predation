# Upgrades, the loadout, and difficulty in words — proposals (2026-11-24)

You asked to think through every upgrade (ship and crew), to rework the loadout (taking an amount, dropping it, taking it again),
and to make difficulty read as the world, not "2/5". The game is **single player first**: everything below works alone, and a crew
only shares it. Nothing here is built until you answer the questions (**Q**). My recommendation is first in each.

---

## 1. Upgrades: each one a new way to do things, not only a bigger number

Your rule: upgrades should *unlock approaches*, not just raise stats. So most below add a thing you can do; the few that are numbers
are marked. Each tier costs credits, samples from the hold, and for the higher ones a part found on a site (as built).

### The ship (fitted at outposts — REFIT)
| Upgrade | Tiers | What it lets you do |
|---|---|---|
| **Drive** *(built)* | 4 | Cross to farther stars; quicker in a system. (number) |
| **Sensors** *(built)* | 3 | Chart farther; the scan reads the threat → its kind and habits → a rough site plan from orbit (no map needed). |
| **Hold** | 3 | Carry more samples and salvage home; tier 2 a cold store (samples never spoil aboard); tier 3 a secure locker (salvage kept through a wipe). |
| **Fabricator** | 3 | Make supplies from the hold: cells from copper, flares from sulfur, medical kits from biomass; tier 3 ammunition. The hold's samples become something to plan with. |
| **Lab** | 2 | Study data drives as well as samples: findings come from them; tier 2 study a creature's remains (its habits written up). |
| **Medical bay** | 2 | Heal fully between sites; tier 2 get a downed crewmate back after a wipe for less. |
| **Comms** | 2 | Radio reaches underground and through buildings; tier 2 more contracts offered at once. |

### The shuttle (fitted at outposts — REFIT)
| Upgrade | Tiers | What it lets you do |
|---|---|---|
| **Launch** *(built as "Shuttle")* | 2 | Leave sooner once started. (number) |
| **Locker** | 2 | A small resupply aboard the shuttle on site (a few of each, from the armoury). |
| **Floodlights** | 1 | Lights the pad and round it: a safe circle at night, seen from far. |
| **Winch** | 1 | Haul a heavy thing aboard from a distance (salvage, a copy unit) without carrying it the last stretch. |

### The crew (fitted at outposts — shared by everybody)
| Upgrade | Tiers | What it lets you do |
|---|---|---|
| **Webbing** *(built)* | 2 | More belt slots. (number) |
| **Lamp** | 2 | A brighter torch, then a helmet lamp (both hands free with light). |
| **Motion tracker** | 1 | New tool: pulses, shows what moves near (and is heard). |
| **Deposit scanner** | 1 | New tool: finds what is in the ground, pinging (and heard). |
| **Tool marks** | 2 | Multitool faster on screws; circuit tester reads through a shut panel. |
| **Suppressor** | 1 | Quieter shots: less draws creatures (ties into the rising pressure). |
| **New weapons** | — | Bought at some outposts, not fitted: a shotgun, a marksman's rifle. |

**Q1.** Keep this list as the plan? Which to build first? *(recommended order: Hold, Fabricator, Motion tracker, Lamp, Locker,
Medical bay, then the rest.)* Anything to drop or add?

---

## 2. The loadout reworked

**The problem you named:** take your limit, drop it on the floor, take the limit again, pick the dropped ones up — the per-person limit
means nothing. And the locker is a screen, not a place.

**Proposal:**
- **No per-person limits.** What limits you is the **armoury's stock** (the ship's real count) and **your belt**. Taking more just
  leaves less for the others and costs more to restock — a real choice, not a rule to get round.
- **Anything of the armoury's put down aboard the ship goes back into the armoury** when you leave the room it is in, or at once in the
  armoury itself — so nothing is lost or doubled lying on the ship's floor.
- **The armoury as a place** (with the ship rework): racks you take things off by hand, each with its count on a label, the mission's
  kit lit; the screen stays as the quick way (and for picking a whole kit at once).
- **Kit presets:** save a kit ("survey", "data job") and draw it in one press, as far as stock allows.
- **Mission kit** (copy unit, beacon parts, markers…) stays loaded in the shuttle by the contract, as now.

**Q2.** No per-person limits, things put down aboard go back in? *(recommended)* — or keep limits and count what each person has taken
in total since landing?
**Q3.** The physical armoury with the ship rework (screen until then)? *(recommended)*

*Answered (2026-11-24): your call to me -- the recommendations taken. Done (FIX 756): no limit per person in a campaign; the armoury's things put down aboard go back into it. The physical armoury waits for the ship rework; kit presets after.*

---

## 3. Risk

**Built (2026-12-14, FIX 1005):** a hazard class from 1 to 5 and nothing else. The Company gives the number. It does not say what lives
there, how far out it is or why the number is what it is. *(This replaces the earlier proposal to put it in words, which told the crew too
much.)* Anything written later for the crew to read goes by the same rule.

---

## 4. The loop (built 2026-12-14, FIX 1004 to 1026)

Made for a long game: 20 to 50 hours and more. A test plays a campaign's money through ("A campaign is a long one", ContractTests) and
has every ship at about 34 hours and everything at about 51, at 24 minutes a mission with one in six lost.

1. **Contracts.** Six set ones in the home system, the first three one at a time; then others beside them, drawn at random, up to five on
   offer, two accepted at once and three after the set ones. Each offer is taken down after 50 to 110 minutes. One finished or failed
   leaves the page. Some have a term (quick, quiet, unhurt) that pays more; from class 3 some pay with a part or a module.
2. **Money** goes on refits, modules, ships and paint. Everything is 222,700 credits: ships 90,500, refits 107,800, modules 24,400.
3. **Ships** are each good at one thing (ShipKind: pace, trade, launchNoise, rescue). The starter is 2.2 times as slow as an even one.
4. **Standing** at each outpost from contracts finished near it (2, 5, 10).
5. **At an outpost you walk:** workshop for refits, stores for kit and selling, shipyard for ships, modules and paint
   (Outpost::PlaceOf). Aboard, supplies are made at the Workshop's bench and samples analysed at the Laboratory's.
6. **Salvage** on about half the sites, carried in both hands.
7. **Milestones** (Firsts), each a paint that is not sold.
8. **Losing the whole crew** costs 15% of the credits, never the last 300.

### Not built, and waiting
- Buying and fitting as two steps, and outposts with more to walk round: the outpost rework.
- A site sent back to after a contract there: with the facilities (Phase 10B).
- Floodlights and a winch for the shuttle, a deposit scanner, a suppressor, more weapons: the items phase.
