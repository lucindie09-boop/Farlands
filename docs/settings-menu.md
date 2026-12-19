# Settings: the evidence, and a shape for ours

The settings screen lives in the native `SettingsMenu` node (`src/godot_bindings/settings_menu.cpp`) — the pause column, the
settings page, Controls, Shaders, the two editors and the tool launcher. This page is
the research for the settings screen's own shape: how deep it should be, how long a
page may be, what a label costs, whether search earns its place, and what the pad, the
defaults and the apply model each demand. It is the sibling of
[main-menu.md](main-menu.md) and keeps its three-way grading: **measured**, **craft
convention**, **unverified**. Most writing about menus is convention stated as fact,
and the deeper this question is followed the more that matters — several of the
strongest-sounding rules below turn out to be one small study or no study at all.

The difference from the title screen matters throughout. The title screen is met once,
with no question in mind. Settings are visited **with a question** — "where is motion
blur", "why is it blurry", "how do I turn this off" — so this is a known-item search,
and the quantities worth designing against are **hops** (clicks to arrive) and
**directness** (how often the first click is on the right path), not beauty.

## What we have today

Measured from the tree, not remembered:

| Thing | Value |
|---|---|
| pause menu | five centred rows, 20 units tall: Resume, Settings, Shaders, Controls, Tools |
| Settings page | one `_build_scrolling_page` with six category headings: General, Block Outline, Crosshair, Sky, Render, Advanced Rendering (the LOD ladder is inside the last) |
| the page's shape | a two-column grid of 150-unit options, per-row reset icons, a 6-unit pill scrollbar, per-category export/import/reset icons, a per-category hint line, a search field over the pane, and a column of six section buttons beside it on a soft black plate |
| rows | sliders, cycle buttons, toggles, colour pickers, all 20 units tall with 8-unit labels |
| scale | 57 option widgets are built on the Settings page |
| other pages | Controls is 14 bindings in one column; Shaders is one row per `data/shaders.json` entry plus a page per shader; Tools is five rows |

So the structure is two levels — pause, then Settings — with the six areas as
*headings inside one long pane*. Nothing is hidden behind a press; everything is
hidden behind a scroll. That is the shape this page is about.

The LOD ladder sits on **Advanced Rendering**, which is now the page's
last area: what a detail slider changes is a property of the picture, so the rows stand
with the light and tone controls and under their own `Level of Detail` heading. Their
numbers travel in the `FAR` *Advanced Rendering* code, because each area's export names
the rows that area shows: a code that carried another area's rows would be a code whose
section and contents disagree. The numbers were moved rather than copied, and both areas'
formats are read leniently so that nothing written before the move breaks — a `FAR` code
from before it ends at the cloud spacing and leaves the ladder alone, and a `FR` code from
before it is version 1, with the ladder bytes still in the middle, read at the offsets it
always had. New `FR` codes are version 2 and carry only fog, MSAA, mipmap bias and the
switches. (The seed-grid far field's own rows — Far Mode, its spacing and reach — were
removed with the mode; a settings file that still carries them ignores them.)

**Reduce Motion is gone.** It was a title-screen and world-entry switch persisted in
`settings.cfg` and read back when the title opened or the transition started, so pressing
it in the open menu changed nothing that session and it read as a dead row; a full-screen
field of falling blocks is exactly the motion worth a switch, but a switch that only
takes effect at the next launch is a lie on the screen. The transition's fade form
(`play_cover(true)`) and the title's still plate remain in their own modules, with
nothing selecting them, and `probe_menu.gd` drives them directly so they do not rot.

## How deep, and how wide

This is the best-measured question in the whole document, because menu depth and
breadth were a research programme in the 1980s and 1990s with several replications.

| Study | Structures | n | Result |
|---|---|---|---|
| Kiger 1984 | 64 items as 2⁶, 4³, 8², 4×16, 16×4 | 22 (as reported) | 4×16 fastest, 8² most preferred; the paper's rule is **menus of eight or nine**, depth minimised |
| [Larson & Czerwinski 1998](https://www.microsoft.com/en-us/research/wp-content/uploads/2016/12/chi98_webdesign.pdf) | 512 items as 8×8×8, 16×32, 32×16 | 19 | 36 s / 46 s / **58 s**; lostness 0.38 / 0.49 / **0.63**; three levels significantly worse than both two-level shapes |
| [Zaphiris & Mtei 2000](http://agrino.org/pzaphiri/Papers/hfes.pdf) | Kiger's five shapes as web pages | 17 | 8×2 fastest (20.3 s), 2×6 slowest (36.0 s); depth drove time, breadth from 2 to 16 did not |
| [blind replication 2010](https://www.sciencedirect.com/science/article/abs/pii/S0953543810000123) | the same three shapes, screen readers | 19 | 80.7% of tasks correct; 16×32 fastest, 8×8×8 slowest — same ordering as sighted users |

What replicates across labs and stimuli:

- **Depth is what costs.** Three levels are reliably slower and more disorienting
  than two, and the effect is large: 8×8×8 took **61% longer** than 16×32 and left
  subjects "very lost" on the authors' scale.
- **Breadth up to a point is nearly free.** Broad-and-shallow beat narrow-and-deep on
  desktop and with screen readers. The exact optimum is not settled: Kiger's data
  says 8–9 per level, Larson & Czerwinski's 16×32 beat 32×16, and Zaphiris found
  16-at-the-top among the slowest. The honest rule is **two levels, roughly 8–32 items
  per level, with the top level nearer 8–16**.
- **Preference ≠ performance.** Kiger's subjects preferred 8² but were fastest on
  4×16; Larson & Czerwinski's preferred 32×16 but were fastest on 16×32. This
  divergence is one of the most replicated findings in the area, and it is the reason
  this page prefers task measurements to opinions about what "feels" right.
- **Miller's 7±2 is not a menu rule.** It is cited as the source of "8 per menu", but
  the studies above explicitly do not support it as a constraint.
- **The one reversal is mobile**: on phones, narrow hierarchies beat broad ones and
  the preference did not move with practice
  ([MobileHCI 2006](https://dl.acm.org/doi/10.1145/1152215.1152248)). A phone is the
  case where the top level itself needs scrolling, which is exactly the condition we
  are trying to avoid.

For us the reading is direct. **Two levels is already what we have** (pause →
Settings); the six categories are inside the measured band; and the risk is not the
count of categories but that a category's contents are a scroll rather than a screen.
A scroll inside a category is a third level in disguise — the same argument as 8×8×8,
paid in a gesture instead of a click.

## The fold

If a pane is longer than a screen, everything below the fold is a second page with no
title. Two well-cited eyetracking corpora put numbers on how quickly attention decays
with distance from the top:

| Study | n | Finding |
|---|---|---|
| [NN/g 2010](https://www.nngroup.com/articles/scrolling-and-attention-original-research) | 21 users, 541 pages | **80.3%** of viewing time above the fold, 19.7% below |
| [NN/g 2018](https://www.nngroup.com/articles/scrolling-and-attention) | 120 participants, 130,000+ fixations | **57%** above the fold, **74%** in the first two screenfuls, 81% in the first three; **>42%** of time in the top 20% |

Both are webpages, not menus, and one consultancy's corpora — but the direction is
unambiguous and it is the same direction as the depth data: content that needs a
gesture to reach is reached less.

The direct comparison of scrolling against other navigation patterns is weaker, and
mostly about mobile forms rather than desktop menus. The best single study is
[Harms et al. 2015](https://deco.inso.ac.at/uploads/harms2015navigation1.pdf) (n=24,
four patterns, long forms): **time and errors did not differ**, but scrolling was
significantly worse on memorability (**1.00** sections recalled against 3.67 for
tabs, 4.50 for a menu, 2.50 for collapsible fieldsets; p=.001), on SUS (**66.4**
against 83.1 / 80.9 / 78.8; p=.019), and on both perceived overview and preference.
Tabs, menus and fieldsets were equivalent on almost everything else.

Scrolling vs paging studies disagree by domain — mobile reading is neutral, surveys
favour paging, mobile search favours pagination — so there is no convergent rule
there. What the menu evidence does say is narrower and more useful: **a pane that fits
one screen needs no navigation pattern at all**, and that is the cheapest way to be
right.

## Naming is the interface

The strongest game-specific measurement is a tree test of settings information
architecture (Dickens / TheResearchThing, 2023), built from the shipped *Ratchet and
Clank: Rift Apart* menu after a card sort, with each group's contents shown so a click
was a real attempt rather than a guess at a label
([deck](https://noti.st/researchthing/iQ9sVq/information-architecture-in-games-setting-menus-a-player-focussed-approach-with-john-dickens)):

| Variant | Direct success | Mean hops |
|---|---|---|
| shipped: Accessibility group, settings duplicated into it and the main body | low | **16.44** |
| Accessibility group kept, duplicates removed, main body unchanged | **lowest** | 14.20 |
| no Accessibility group, no duplicates, settings re-homed | **41%** | **9.25** |

- **Removing a duplicate without re-homing the setting is a regression.** Variant 2
  had the lowest directness and the most wrong selections, because the setting had been
  deleted from where players looked and left in the group it was moving out of. The
  grouping change and the navigation change must land together.
- **A special group is only found if players already know the word.** Only Colourblind
  Filters (65%) and Text-to-Speech (75%) were actually chosen through the duplicated
  Accessibility group; the other twelve duplicated settings were found there 0–25% of
  the time. *Auto* and *Assist* pull players toward such a group whether or not the
  setting belongs there.
- **Every failure was a word.** Double meanings ("Prompt" read as a tutorial message),
  game-specific terms, technical speak, abbreviations (**HUD** was a barrier even
  spelled out), prefixes that promise a home they do not have (a player expecting
  *Aim Assist* beside *Aim Mode*), and group names that do not describe their contents.

The card sorts behind and beside it say the same thing with numbers:

- 60 settings, 10 participants, 6 given categories: **>75% of settings were not
  unanimously placed**, **25%** were flagged as hard to understand from the name, and
  only **9 of 60** were not seen as fitting more than one category
  ([Insomniac case study](https://tylerjnorman.com/settings-optimization)).
- Players with a disability sorted **21** settings into Accessibility on average;
  players without sorted **6**. The same word means different things to different
  people, which is why a label is not a taxonomy.
- **Visual group boundaries help — when the groups are meaningful.** A CHI 2015 menu
  study (n=36) found that grouping by a relationship users recognise sped known-item
  search, while grouping unrelated items into the same boundaries made it much slower
  ([paper](https://dl.acm.org/doi/10.1145/2702123.2702177)). Decoration between groups
  is not the mechanism; meaning is.
- Players expect a feature's settings to live together — subtitle size and colour with
  subtitle on/off ([PEAS deck](https://on.notist.cloud/pdf/deck-c6ee829e5fc64205.pdf)),
  which is the shared-prefix rule with a better justification: group by **the thing the
  player is trying to fix**, not by the word they happen to share.

## Search, and the keyboard problem

Search is the application-UI answer to a deep tree, and the evidence for it is
weaker than its reputation:

- On websites, most people browse first: across nine studies, 25 tasks and 1,500+
  users, about **14% started with search** (90% confidence 11–21%), with a range of
  2–75% by task ([MeasuringU](https://measuringu.com/search-browse/)).
- Search rises when labels fail: Katz & Byrne found under 10% using search normally
  and almost **40%** when faced with "narrow, low-scent menus". That makes search
  usage a **symptom of a labelling problem**, not a solution to one.
- There is no published usage data for search *inside* Windows or macOS settings; the
  platform vendors document the feature, not its share. That is a gap, not a green
  light.
- A gamepad makes the cost concrete. Controller text entry runs at roughly **6–12
  words per minute** in the studies that measured it (7.72 vs 6.34 WPM for alphabetic
  vs multi-tap selection, n=10
  [CHI 2007 paper](https://deco.inso-world.com/uploads/chi2007_gamecontroller_textentry.pdf)).
  A search box on a pad is a text-entry chore in front of a task that should take two
  presses.

The rule that follows: **build the browse structure so it does not need search**, and
if a finding later shows one area failing, the fix is that area's name and grouping.
Search becomes worth its cost at a scale we are nowhere near, and it should never be
the only route to a setting. What the page has now is the smallest version that keeps
that rule: a filter that hides rows on the page you are already on, with the six names,
the headings and the scroll still carrying the structure (see *Skipping to a section*).

## The pad, the television, and the focus ring

Our screen runs on a PC, but the settings screen is the one place a player is doing
nothing but reading and pressing, and the console guidelines are the only published
numbers for that situation:

| Guideline | Requirement | Why it matters here |
|---|---|---|
| [XAG 101](https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/101) | body text at least **26 px at 1080p** (52 px at 4K), with player scaling | our 8-unit label is 16 px at GUI scale 2 — fine for a PC at desk distance, short of the console threshold |
| [Microsoft TV design](https://learn.microsoft.com/en-us/windows/apps/design/devices/designing-for-tv) | interactive elements **≥32 effective px** tall; **≤6 clicks** edge to edge | our 20-unit row is 40 px at scale 2, and six categories plus a pane is inside the click budget |
| [XAG 107](https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/107) | UI navigable by **digital and analog** input; single, non-simultaneous presses; settings reachable by keyboard alone | a slider must move in discrete steps; a held stick must not skip sections |
| [XAG 112](https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/112) | all pathways to settings fully accessible; navigation order logical and consistent; **a persistent link back** on every submenu | the settings page is a submenu, and Escape/Back is that link |
| [XAG 113](https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/113) | a **highly visible** focus indicator that never moves off-screen | with a rail plus a pane there are two regions; exactly one may be lit |
| [XAG 106](https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/106) | narration covers labels, sub-labels, **values** and descriptions | our "Label: value" row text is already the narration model — keep it textual, not painted on a swatch |

Two additions gaming-specific enough to be worth stating: [GAG](https://gameaccessibilityguidelines.com/basic/)
asks that all UI be reachable **with the same input method as gameplay**, and that the
game be startable without navigating multiple menu levels; and
[GAG's guidance](https://gameaccessibilityguidelines.com/why-and-how/) says not to hide
accessibility options away in settings alone — they also belong in tips and tutorials.
The second is a discoverability rule for a menu we do not have yet, and the first is an
argument for keeping the settings screen one press from pause.

## The controls, and what each one is measured to cost

| Control | Evidence | What to use it for |
|---|---|---|
| slider | [MeasuringU 2021](https://measuringu.com/time-and-preference-numeric-slider-desktop-mobile), n=212: sliders **37% slower** than radio scales and preferred less than 2:1, with no difference in the answers | ranges where the effect is visible while dragging; end points are discoverable without a press |
| slider + value | [NN/g](https://www.nngroup.com/articles/sliders-knobs/): precise values are hard to target; pair the slider with a visible value, and link a text field or stepper when exactness matters; feedback within **0.1 s** | ours already shows the value on the track; a pad step is the equivalent of the stepper |
| stepper / cycle button | no head-to-head study found. NN/g: steppers suit values near a clear default and few increments | short, well-understood sets (GUI scale 1–4); a cycle **hides the set**, so never use it where the player has an opinion about the range |
| toggle | no study specific to settings; the platform guidance is that the change takes effect at once | binary behaviours on/off, which is most of what ours are |
| preset | [Apple](https://developer.apple.com/documentation/metal/improving-your-games-graphics-performance-and-settings) recommends a few reliable sets rather than every option; **no study found** on presets helping novices | a quality preset as a convenience, with its changes shown |

Presets are the weakest evidence in this table: Apple's guidance is reasonable, not
measured, and no study was found for the two questions that matter — whether a preset
helps a player who does not understand the individual settings, and whether showing
the values it overwrote helps. A preset that silently changes an accessibility row is
a trap either way, and showing what it changed is cheap enough to be craft worth
paying for.

The one measured trap: **a slider is slower than a discrete control** and players
dislike it for exact values. Our sliders carry a value readout, which is the standard
mitigation, and every one that matters should also answer a pad's left/right step.

## Defaults are the design

- **Status-quo bias is measured and large.** In Samuelson & Zeckhauser's experiments
  (486 students), an option was chosen **95%** of the time when framed as the status
  quo, **86%** when neutral, and **72%** when explicitly framed as the alternative
  ([paper](https://rzeckhauser.scholars.harvard.edu/sites/g/files/omnuum4441/files/rzeckhauser/files/status_quo_bias_in_decision_making.pdf));
  two preregistered replications (n=311 and 316) supported it in three of four
  scenarios. Reversible game preferences are not pension enrolment, but the mechanism —
  the default is read as the recommendation — is the same one players report.
- **A 2011 UIE study of several hundred Word config files found <5% had changed any
  setting** ([UIE](https://archive.uie.com/brainsparks/2011/09/14/do-users-change-their-settings)).
  One application, fifteen years ago, self-selected sample — the weakest number here,
  and the only one of its kind.
- **Self-report contradicts the extreme version of that.** In the Insomniac survey
  (n=92), **52% said they adjust settings during most gaming sessions**. Both can be
  true: most players never open settings; the ones who do open it constantly.

The practical conclusion is the one every platform guideline also reaches: **choose
defaults that suit most players, and keep the reset paths that let the rest undo an
experiment.** Our per-row undo and per-category reset already do the second half; the
first half is a content question, not a layout one.

## Applying a change

- **Immediate, no Apply.** Windows' own UX guidance says not to use Apply in ordinary
  dialogs at all — it belongs to property sheets where the user keeps the window open
  to compare; Apple and Android both say to reflect a change at once. There is **no
  controlled study** comparing Apply with immediate application. Ours already applies
  live, and live is what lets a player judge a visual setting without leaving.
- **One setting can make the screen unusable.** A display-mode change is the classic
  case, and the industry's answer is a timed confirm: **20 s** in GNOME, **15 s** in
  Windows' documented prompts, reverting automatically if unanswered. GNOME's own
  issue history dates the prompt to 2009 and notes the accessibility hazard of a short
  timeout. No study establishes an optimal duration. Our equivalent is **GUI Scale**,
  which resizes the interface the menu is drawn on: it needs a bounded step or a
  keep-or-revert window, not a free 1–4 cycle.

## Labels in a fixed-width interface

- **Text grows when translated.** Planning figures run **25–35% for German** and
  **20–35% for Finnish**, and short labels grow proportionally more
  ([DTP reference](https://dtp-services.de/resources/text-expansion-in-translation)).
  Microsoft's official stress test is to pad English strings by **40%** for
  pseudolocalisation, while warning that individual strings can grow 200–400%
  ([Microsoft](https://learn.microsoft.com/en-us/globalization/methodology/pseudolocalization)).
- **W3C's layout guidance is the usable rule**: allow text to reflow and avoid small
  fixed-width containers ([W3C](https://www.w3.org/International/articles/article-text-size.en)).

For us this is a constraint on the rail and on `UNIT_OPTION_W`: the 150-unit option
and the 200-unit button are sized to the longest *English* label today. A rail that is
exactly as wide as its longest English category name is a rail that breaks on the
first translation, and a two-column pane whose labels were tuned to English may become
a one-column pane in German. Leave the headroom now or pay for it later.

## A shape for ours

Hypothesis, to be tested rather than shipped as taste — every row now carries the
number that argues for it:

| Element | Proposal | Evidence |
|---|---|---|
| pause menu | unchanged: Resume, Settings, Shaders, Controls, Tools | five peer rows; six clicks edge-to-edge is the platform budget and we are inside it |
| depth | exactly two levels: pause → Settings, then a pane | three levels measured ~60% slower and far more disorienting; a scroll inside a pane is the third level in disguise |
| rail | six rows on the left of the centred block, the existing 20-unit row and `button.png` | categories visible at all times; 6 sits inside the measured 8–32 band and Kiger's 8–9 |
| pane | that category's rows in the existing two-column option grid | pairing is content (Crosshair/Block Outline read left/right on purpose), not the page's structure |
| length | **each pane fits one screen at every GUI scale**; a pane that does not fit is split | 74% of attention is in the first two screenfuls; scrolling cost memorability and SUS in the only direct comparison |
| heading | the category's name, with its export/import/reset icons | the codec is already per category, and the heading is where those actions belong |
| footer | Back and Done; the hint line below | XAG 112's persistent way back |
| memory | reopen on the last category used | Apple's guidance; removes a hop from the second visit, which is the common visit |
| arrival focus | the rail, on the remembered category | pad players need a ring at once; XAG 113 |
| search | a filter box over the pane, hide-not-navigate (built) | 14% of web users search first and ~40% only when labels fail, so this filters the page you are on rather than becoming the way in; 6–12 WPM of pad typing is why it is optional |
| no renames for now | rebuild the IA from a card sort, then validate with a tree test | >75% of settings are ambiguous across categories; the labels are where findability dies |

Two consequences that are ours, not from a study:

- **The rail costs the pane width.** A 200-unit rail is half of the current pane's
  width; either the rail is narrower than a full button or the pane loses its second
  column. Which one is right is a measurement at the smallest supported window and the
  largest GUI scale.
- **A category must fit one screen at GUI scale 4**, where a 20-unit row is 80 px. That
  makes "fits" a per-category test, and the long categories are the ones to split. It
  also means the rail's own text must survive the same scale, which is where the
  26 px-at-1080p console threshold becomes a warning rather than a rule: at scale 2 our
  8-unit label is 16 px, and the settings screen is the wrong place to be short of
  legibility.

## Naming, still the hard part

The measured failure mode is the word, not the widget. Two current labels have to
justify themselves before anything is rebuilt:

- **"Advanced Rendering" and "Render"** are two peers whose names do not tell a player
  which holds what. That is the *misleading group names* class, and no layout fixes it.
- **"Sky"** holds colours and cloud layers; a player asking about the sun and a player
  asking about fog both start somewhere, and the name decides whether either arrives.

So the grouping should be rebuilt from a card sort of our own rows, in players' words,
then validated with a tree test that shows contents. Candidate words are hypotheses to
put on cards, not decisions: Display, World, Interface, Crosshair, Controls,
Accessibility. The test decides, and the target to beat is today's page — not a
studio's.

Inside a pane the same rule applies: settings that share a word share a home, and a
label states what the player sees rather than how the engine works. *LOD*, *VSync*,
*MSAA*, *mipmap* and *AO* are the class the study found failing; a technical name is
acceptable only where its own value is the explanation ("MSAA 3D: 4x" is a number a
player can compare, which is why that row already reads that way).

## Geometry and colour that carry over

The title screen's measurements are the interface's, not its page's: 20-unit rows,
8-unit labels, 4-unit gaps, the 8-unit margin inside the box, one accent for focus,
and a focus state carried by a bar or a fill and not only a hue
([main-menu.md](main-menu.md)). Two additions matter for settings specifically:

- **Contrast against the brightest frame.** These pages are bare over the dimmed world
  (`BOX_COLOR` is transparent), so every label is measured against a moving backdrop:
  4.5:1, checked against the brightest hour, at the largest GUI scale.
- **Focus that survives a full pane.** WCAG requires a visible indicator with no time
  limit, and XAG 113 asks for a highly visible one; with a rail and a pane the rule is
  that focus is always in exactly one place and the other is visibly not focused.

## The section plate

Every section of a scrolling page stands on a soft black plate: the inventory
screen's own drop shadow (`assets/shaders/section_shadow.gdshader`), at the same
alpha (0.3375), the same 10-unit falloff and the same 2-unit drop as
`assets/shaders/inventory_shadow.gdshader`. The inventory's shadow is a halo outside
an opaque panel; here there is no panel, so the shadow's interior is the plate the
rows stand on, and it is what separates a section from the world behind it. Measured
on the page at GUI scale 2: 20 px of falloff, a 4 px drop, and a plate exactly the
section's own union — the heading row and the grids under it. It has one number the
inventory's shadow does not: a 6-unit corner radius, so the plate and its halo follow
a rounded outline instead of a squared one. The shader's distance is the rounded
box's, and with the radius at 0 it is exactly the square one the inventory measures.

Three of the consequences are geometry rather than taste:

- The plate is a child of the content box and is drawn before the scroll, so the
  rows are always over it; the box clips it, so a section scrolled out of the window
  cannot paint over the title.
- The box is wider than its rows by the halo on each side, and the air that keeps a
  plate's halo off the box's edge is a margin *inside* the scroll, not an inset of it.
  The scroll has to reach the pane's top and bottom edge: its own clip is what cuts a
  row off, and an inset scroll cut rows 28 px inside the pane while the fade was still
  fully opaque — the hard bevel edge the fade exists to remove. With the scroll at the
  pane's edge the cut lands where the mask is already transparent. Sideways, the
  scrollbar is drawn inside the scroll's right edge and the container keeps more room
  for it than the bar is wide, so the left inset is the bar's room (24 units at GUI scale
  2) and the right one the box padding (10): that alone centres the 352-unit row column,
  which is what puts the plates, the grid and the settings on the title's centre line.
- Sections are `UNIT_SECTION_GAP` (24 units) apart. A plate's falloff reaches 10
  units down and the next one's 10 up, plus the 2-unit drop, so 24 units leaves 2
  units of clear air and no two plates meet. At the 4-unit gap the page had before,
  the two halos overlapped and the seam between two sections was darkened twice.

`probes/probe_settings_shadow.gd` pins it headlessly: one plate per area, each drawn
before its rows, each exactly its section's rect, each inside the box's width, and no
two of them meeting (it prints the air between two plates). It also scrolls the page
300 units and checks the plate moved with the section. What a probe cannot see is
whether the plate reads well over the world; that is the rendered frame.

## The pane's edge

The pane no longer ends at the box's rectangle: its top and bottom edges fade over
`UNIT_PANE_FADE` (12 units, 24 px at GUI scale 2), so a row or a plate scrolling under an
edge dissolves instead of being cut off at a line. Measured from the mask's own texture at
GUI scale 2: alpha 0 at the first and last row, 0.5 twelve pixels in, and 1 from 24 px
inward, so the ramp is exactly the band and nothing dims past it.

The mask is a `TextureRect` the pane's own pixel size carrying that gradient, with the
scroll and the section plates as its children and `clip_children` set to **only**. It has
to be a texture and not a shader: Godot builds the clip mask from the node's own pixels and
only then runs its material, so a shader on the mask paints over the pane instead of
masking it — measured, the pane became a flat white rectangle. The ramp is made one pixel
wide and then widened, and the pane's last 18 units are filled opaque again, because the
scrollbar is not part of what fades: it runs the pane's whole height, and a track that
dissolved at both ends read as a bar stopping short rather than as an edge going soft. The
texture is rebuilt only when the pane's size changes. The empty-search line stays outside
the mask: it is one line in the middle, with nothing near an edge to fade.

The mask only works if nothing else cuts the rows first: the scroll's own rectangle is
the pane's, top and bottom, so its clip lands exactly on the mask's transparent edge and
the fade is the only thing a row meets on the way out. The rows' clearance from the edge
is a margin inside the scroll (14 units, 28 px), which also keeps the first heading clear
of the band at rest.

`probes/probe_settings_shadow.gd` pins it headlessly: the mask is a clip-only node whose
texture is 1 × the pane's height, clear at both ends, half opaque a band's width in and
fully opaque through the middle, with the scroll and every plate as its children; the
scroll's rect is the pane's rect, the first row starts clear of the band, and the bar's own
column keeps full alpha at both ends.

## Rows that are off

A row that cannot change anything while an option above it is off is drawn at
`DEPENDENT_ALPHA` (0.55): darker enough to read as inactive at a glance, light enough that
the value it holds — and will go on using the moment the option is switched back on — is
still legible. Measured from the widgets themselves at GUI scale 2: with the outline off,
the outline's colour, thickness and opacity rows and the pulse switch read 0.55, and so do
the pulse's three numbers; the outline switch itself stays 1.00. Switching the outline on
returns them to 1.00 at once, and the pulse's numbers only once its own switch is on too.
The overlay's rows follow its switch the same way, and on the crosshair area the cross's
rows follow the cross and the dot's follow the dot.

The rule is a tag on the widget (`_tag_needs`), not a rule built into it: a row may name any
number of switches, and a switch may hold any number of rows, which is what lets "Outline
Pulse Speed" need both the outline and the pulse. `_wire_needs` paints the tags once and
again on every press of a switch they name — from this page, a press is the only way one of
these can change. A dimmed row stays usable: the point is to say "not now", not to make a
player switch the parent on to pre-set a value, so nothing is disabled and no press is
swallowed.

`probes/probe_settings_dependants.gd` pins the wiring, which is the part that can rot: a
row naming a switch the press does not repaint would sit bright forever and look adjustable.
It checks the dim with the outline off, the brightening on the outline's switch, the pulse's
rows needing both switches, the dot's rows following the dot, the master switch staying
bright while a switch under it dims, and every switch pressed back to where the player left
it.

## Skipping to a section

The page is long: six areas, 58 rows, and most of them below the fold. The six area
names therefore stand as one column of buttons to the right of the pane, each
scrolling it to the area it names — a press where the alternative is a drag and a
guess. The railing above is why this is worth doing rather than a redesign: the six
sections are the right grouping, and what they need is a way to arrive at them
directly.

Measured on the page at GUI scale 2, with `probes/probe_settings_shadow.gd` printing
the rectangles:

| Thing | Value |
|---|---|
| the column | six 20-unit rows in one stack, starting on the pane's own top edge (y 96 px) and as tall as its buttons (280 px), 8 px clear of the box: the pane keeps the page's centre (176–976 px), its scrollbar runs 944–956, and the column runs 984–1148 |
| a button | 20 units tall and the whole column's width — the longest name plus the bevel's four-texel caps and 4 units of air a side — so the six names make one edge and none clips |
| the plate | the sections' own shader (`section_shadow.gdshader`) behind the column at the same alpha, 10-unit falloff, 2-unit drop and 6-unit corner: 20 px of halo above and to the sides, 24 below, exactly the column's rect |
| the centring | the pane stays on the page's centre line (800 px of a 1152 px page, centre 576), its rows and plates with it (204–948 px) and the title, search field and footer actions on the same line; the column stands in the margin to its right |
| the cost | none in height: the box is 472 px tall at 648 px of window, 56 px more than when the buttons stood under the title, because the column stands beside the pane — and `UNIT_PANE_GROW` takes 4 units back at each end of it, which is 16 px the rows could not use before |
| a press | the pane's scroll offset becomes that section's first node less the 10 units of halo its plate needs above it — 1432 px for the fourth area, which lands its heading 20 px below the pane's top; the first area's jump would move 8 px, less than that halo, so it returns the pane to 0 |

The column is a child of the page rather than of the content box, like the title: the box
clips, and this is chrome standing outside it. Its plate is the one thing added *before*
the box rather than after it, so a halo reaching past the box's edge cannot wash the rows,
which are drawn with the box. The column is built from the page's own sections, so a
seventh area is a seventh button and nothing else on the page moves. The pane itself is
the thing the page centres, so the column spends the right margin rather than pushing the
settings off centre; a window narrower than pane + column + halo (about 1,184 px at GUI
scale 2) cuts the plate's right halo, the same limit that puts the pane off a small window.

The column also says where you are. All six buttons are toggles in one `ButtonGroup`, so
exactly one is lit, and it is the section under the pane's top edge — the last section
whose first node has passed it. A jump stops by the same rule, so a press and a drag
agree: landing on Sky lights Sky rather than whichever section the pane happened to
stop in. The lit button wears the bevel's pressed state with the sections' own heading
colour (`HEADING_COLOR`, 0.38/0.85/0.78), so the column and the heading it names read as
the same thing. The marker is written by the same deferred refresh the plates use —
one pass per scroll value and one per re-sort — and a button is only rewritten when
its state changes, because a drag delivers a scroll value for every pixel.

Above the pane, in the 20-unit band between the title and it, sits a search field: the
skin maker's naming box — a `LineEdit` on the slider's groove, the house font, "Search
settings" where a name would be — a slider's row and a sixth, 172.5 units (345 px against
the pane's 800 at GUI scale 2), its text centred because there is no label column beside it
to start after, and 8 px clear of the pane below it. It is a **filter**, not a way in.
Typing hides
every row whose own name (the label column, lowercased, tagged on the row as it was
built) does not hold the text, so the page is the same six areas with fewer rows in
them. An area with no match loses its heading and its plate with its rows — a heading
standing over nothing is a title for nothing — and a search that matches no row at all
leaves the pane saying `No settings match` on a line of its own, centred, in the plates'
own description colour, over the pane rather than in the scrolled column so the plates, the
section buttons and the scrollbar never have to know it exists. Clearing the field puts
every row, heading and plate back. That distinction is why it
does not contradict the research above — search-*first* navigation is what the 14%
figure is about, and this box never becomes the only route to a setting, because the
names, the headings and the scroll all still work. Measured at GUI scale 2: 72 rows on
the page, 8 of them hold "outline" — one of the six plates then refits to its shrunken
section and the other five go with the headings they belonged to. The field takes the
20-unit band between the title and the pane and 4 more for the gap under it, which puts
the content box's top at y 96 and its height at 472 px of 648. Its text is a quarter over
the rows' own 8 units (16 px at GUI scale 2), the size of every other label on the page:
the box around the text is what marks it as the thing to type in.

What the probe pins: six buttons in the page's order carrying the six heading names,
the column right of the scrollbar and starting on the pane's top edge, the pane centred on
the page, the plate behind the column exactly the column's rect, measuring its own size,
with the sections' own numbers and drawn behind the box, every label inside its button, the fourth
button landing its heading exactly the halo's width below the pane's top, the first
button returning the pane to 0, exactly one lit button — the first section at the top,
the second after a 288-px drag of the same pane — and the search field between the
title and the pane, a slider's row and a sixth wide, centred over the pane,
filtering 72 rows to the 8 that hold its text, with the plates refitted or gone with
their sections, a no-match search taking all six headings and showing the one line, and
every row and heading back on a cleared field. What it cannot see is whether the lit state is legible next to
the five unlit ones, or whether a mostly-empty filtered pane still reads as a page;
those are the rendered frame.

## The screen behind it

The menu no longer drops a flat wash. It opens the inventory's own treatment: the world
blurred by the screen-blur registry entry (`blur`, at the inventory's 0.6 amount and 1.4
radius), one 35% black scrim over it, and the inventory's vignette
(`assets/shaders/inventory_vignette.gdshader`, start 0.62, alpha 0.30) between the scrim
and the pages. Measured in the tree: scrim at index 0, vignette at 1, page at 3 — every page
is above both, and the vignette's black lands on the scrim's rather than under it.

Two consequences are why this is the inventory's treatment and not a new one. The blur chain
is dropped under the HUD (`set_under_hud(true)`) before the pass is switched on, so the menu,
its scrim and its vignette are never painted by it — only the frame beneath them is. And the
blur is handed back exactly as the world had it, because `N` can leave the world's blur on
and the Shaders page can leave its own numbers on that row; closing the menu must not undo
either. `probes/probe_settings_shadow.gd` pins both halves: the world set to 0.2 / 1.8 /
enabled opens the menu at 0.6 / 1.4 and comes back at 0.2 / 1.8 / enabled.

The pass is borrowed, and what the settings file keeps is the player's. A save can land
while a screen is up — the menu saves half a second after a row changes, and again on exit
— and it used to record whatever the pass held at that moment, which was the panel's
0.6 / 1.4. That is what made opening the menu or the inventory change the Screen Blur the
player had set. The native `BlurChain` now records the entry's own state when a screen
borrows it (`begin_panel_blur`, released by `end_panel_blur`) and answers
`player_blur_state()`; `_save_settings` writes that for `blur_enabled`, `blur_blur_amount`
and `blur_blur_radius` instead of the live numbers (the key is the registry's id plus the
uniform's name, which is why the amount reads `blur_blur_amount`). Both screens call it
*before* they set their own numbers — a snapshot taken after them records the panel's — and
you can tell its two halves apart by what they hold: without them the pass is read live,
with them the player's numbers stand in where the panel's are showing.

Handing the pass back is the player's state and not the screen's, because the screen is not
the only thing that can change it while it is up. A press on the Screen Blur switch on the
Shaders page is recorded (`note_player_switch`, called from the row's own handler in
`_shader_switch`) and a strength or offset the player dragged is kept as it landed, so
closing the menu leaves Screen Blur *off* if that is how they left it. Handing back the
borrowed switch is what used to turn it on again the moment the menu closed.

`probes/probe_inventory_blur.gd` pins the save: with the inventory up at 0.6 / 1.4 and the
world at 0.4 / 1.9 / off, a save writes 0.4 / 1.9 / off, and a save with the panel down
writes the live 0.35. `probes/probe_settings_shadow.gd` pins the switch: it opens the
Shaders page, presses the real Screen Blur button, closes the menu and holds that
`is_enabled("blur")` is still false afterwards.

## How to test it

The methods are the studies', reduced to what we can run:

1. **Card sort** the current row list (58 rows) with a handful of players, in their
   words. Count settings that land in more than one pile and settings nobody
   understands; those are the renames.
2. **Tree test with contents shown**, twelve known-item tasks, one attempt each.
   Record **direct success and hops** per variant: today's headings, the rail, and the
   re-sorted rail. Ship the one that beats today's page.
3. **One-screen test**: every pane, at 1280 and 1920 wide and at GUI scale 1–4, with
   no scrolling. A pane that does not fit is a pane to split.
4. **Pad-only run**: is anything focused on arrival, does Back do one thing, is the
   rail/pane traversal free of dead ends, does a slider move in discrete steps, does
   every row announce its name and value, and does a section button put focus at the
   top of the section it jumped to.
5. **Brightest-frame contrast audit** on the rail and the pane at every hour.
6. **Time to find**, first visit and second visit separately — the memory rule exists to
   make the second visit shorter, so measure both.
7. **The "did it work" check**: change a setting and ask what changed, per control
   type. Anything that cannot be answered from the screen needs a preview or a better
   row.
8. **A localisation stress test**: pseudolocalise the labels by 40% and confirm the
   rail and the panes still fit.

## What not to do

Eleven pause rows; a scroll as the only structure; a category named with a word that
also names another category; an Apply button; duplicate settings in two groups (the
one measured anti-pattern); an accessibility-only group when players do not know the
word; abbreviations and engine terms in labels; search in place of an architecture;
a pane that needs scrolling at the default scale; focus lost on arrival; rows whose
current value is invisible; a one-click setting that can make the interface unreadable
with no way back; three levels of menu to reach an option.

## Where the numbers come from

**Measured, replicated**: depth costs and two levels beat three (Kiger 1984; Larson &
Czerwinski 1998; Zaphiris 2000; the 2010 blind replication); preference diverges from
performance (all of the above); semantic grouping helps known-item search and
arbitrary grouping hurts it (CHI 2015); status-quo framing shifts choices (Samuelson &
Zeckhauser 1988, with two preregistered replications); scrolling is worse than
tabs/menus/fieldsets for form navigation on memorability and SUS (Harms 2015);
attention decays down the page (NN/g's two eyetracking corpora); most web users browse
before they search (MeasuringU, nine studies); pad text entry is slow (the CHI 2007
selection-keyboard studies).

**Measured once, treat as direction**: the settings tree test's 41% / 9.25 hops; the
card sort's 75% ambiguity and 25% unclear names; the Insomniac prototype's satisfaction
gains (n=10); the 52% self-reported settings habit; the 37% slider penalty (n=212);
the 6–12 WPM text-entry range.

**Craft or platform guidance, not measurement**: 4–8 categories; the rail instead of a
second menu; ≤6 clicks edge to edge; 26 px at 1080p; presets plus depth; the
keep-or-revert window and its duration; sliders over cycle buttons; value on the track;
the 40% pseudolocalisation figure.

**Unverified**: that a rail beats a scroll *for our players* — that is what the tree
test is for; that search helps at our size; that any specific category count is
optimal; the exact pane heights, which are measurements to take; and the Drexel
settings thesis, whose participant count and results could not be retrieved, so
nothing here rests on it.

## Seeing it in the game

The card shape is a preview rather than the menu: `FARLANDS_SETTINGS_RAIL=1`
(or `-- --settings-cards` on the launch's command line; the rail preview's own
`-- --settings-rail` still opens it) makes Escape build the six areas as one
bordered card each — the area's name, one line saying what it holds, and a single
column of rows — and with it unset the page is exactly today's. Every row, reset
and code is the page's own, so what the preview shows is the shape: the cards, the
line under each name, and the row whose label and control have separate columns.

That last one is why the row changed at all. On today's page a slider's label is a
label centred on the track, so the thumb is drawn through the value —
"Outline Pulse Min: 0.75" with the handle sitting between the value's own digits.
The card row puts the name in its own column and the value in a column past the
track's right end, so the thumb travels a track with no text on it.

`probes/probe_settings_cards.gd` builds it headlessly and checks six cards each
with a name and a description, that no row's label overlaps its control, and that
a slider's value column starts past its track's end; its `-- --off` arm is the
control, rebuilding the shipped page and checking it is unchanged (six headings,
no cards, sliders unsplit). Whether a card *fits one screen* remains a
measurement at GUI scale 4, which no probe can read for you. The card page's box
computes narrower than today's two-column one (one 300-unit row against two
172-unit columns), so the 4x fit gets easier, not harder.
