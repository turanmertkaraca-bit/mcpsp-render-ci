#!/usr/bin/env python3
"""Regenerate + run the eating / damage / starvation proof.

Everything under test is extracted from the shipped sources on every run, so the
test cannot pass against a stale copy of the logic:

  src/world/entity/player.h    FoodStats, Player's food/damage declarations
  src/world/entity/player.cpp  FoodStats::{addStats,addExhaustion,tick,onUpdate,
                               setFoodLevel,setSaturationLevel};
                               Player::{canEat,startUsingItem,stopUsingItem,
                               completeUsingItem,resetFoodStats,starve,
                               actuallyHurt,hurt,addExhaustion}
  src/world/entity/mob.cpp     Mob::{hurt,actuallyHurt,getDamageAfterArmorAbsorb,
                               heal,die,animateHurt,isAlive}
  src/world/item/food_item.h   FoodItem / BowlFoodItem declarations
  src/world/item/food_item.cpp FoodItem::{use,useTimeDepleted},
                               BowlFoodItem::useTimeDepleted
  src/world/item/item.h        the ITEM_* ids
  src/world/item/item.cpp      the (nutrition, saturationModifier) rows of
                               Item::initItems(), rebuilt as real FoodItems

Only engine *shape* is hand-written: Level (difficulty + silent audio), Entity,
the Mob base's cosmetic members (sound names, knockback, AI bookkeeping), the
Item base class, a recording model of the Inventory operations that
completeUsingItem() picks between, and an armour model that exposes
getArmorValue()/hurtArmor() as counters. Nothing the test asserts about hunger,
the eat gate, damage, or starvation cadence is reimplemented here -- those
bodies are the shipped ones.

What this test CANNOT reach on the host: screen_dead, because the game loop that
maps health <= 0 onto it lives in client/player/player.cpp and
client/gui/screens/ and needs PSP input+GUI. That path is traced in the report
instead of faked. The one thing about it that IS testable -- that a respawn
resets the hunger state -- is asserted through the real Player::resetFoodStats().
"""
import re, subprocess, sys, os
HERE = os.path.dirname(os.path.abspath(__file__))
SRC  = os.path.abspath(os.path.join(HERE, '..', '..', 'src'))

def rd(p):
    return open(os.path.join(SRC, p)).read()

hdr   = rd('world/entity/player.h')
src   = rd('world/entity/player.cpp')
mob   = rd('world/entity/mob.cpp')
fhdr  = rd('world/item/food_item.h')
fsrc  = rd('world/item/food_item.cpp')
ihdr  = rd('world/item/item.h')
isrc  = rd('world/item/item.cpp')
lp    = rd('world/entity/local_player.cpp')
etyp  = rd('world/entity/entity_types.h')

m = re.search(r'EXHAUSTION_DAMAGE\s*=\s*([\d.]+)f', src)
if not m: die('Player::EXHAUSTION_DAMAGE not found in player.cpp')
exh_damage = m.group(1)

m = re.search(r'BaseEnemy\s*=\s*(\d+)', etyp)
if not m: die('EntityTypes::BaseEnemy not found')
et_base_enemy = m.group(1)

m = re.search(r'IdArrow\s*=\s*(\d+)', etyp)
if not m: die('EntityTypes::IdArrow not found')
et_id_arrow = m.group(1)

def die(msg):
    sys.exit('FATAL: ' + msg)

def need(pat, text, what):
    m = re.search(pat, text, re.S)
    if not m: die(what)
    return m.group(0)

def grab(scope, sig, kind, text):
    """Pull one out-of-line definition verbatim, e.g. `void FoodStats::tick(...)`.

    Brace-matched rather than regex-matched: these bodies contain string
    literals with braces in them, and a backtracking pattern over ~500 lines of
    source is unusably slow.
    """
    head = re.compile(kind + r'\s+' + scope + r'::' + sig + r'\(')
    m = head.search(text)
    if not m: die('%s::%s definition not found' % (scope, sig))
    i = text.index('{', m.end())
    depth, j = 0, i
    while j < len(text):
        c = text[j]
        if c == '/' and text[j:j+2] == '//':      # comments may contain quotes
            while j < len(text) and text[j] != '\n': j += 1
            continue
        if c == '/' and text[j:j+2] == '/*':
            j = text.index('*/', j) + 1
        elif c == '"' or c == "'":
            quote = c
            j += 1
            while j < len(text) and text[j] != quote:
                j += 2 if text[j] == '\\' else 1
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return text[m.start():j + 1]
        j += 1
    die('%s::%s body is unterminated' % (scope, sig))

# --- the shipped food table -------------------------------------------------
ids = {}
for m in re.finditer(r'\b(ITEM_\w+)\s*=\s*(\d+)', ihdr):
    ids[m.group(1)] = int(m.group(2))

rows = []
for m in re.finditer(
        r'new\s+(BowlFoodItem|FoodItem|SeedFoodItem)\(\s*(ITEM_\w+)\s*,\s*'
        r'([\d.]+)f?\s*,\s*([\d.]+)f', isrc):
    cls, name, nut, sat = m.group(1), m.group(2), m.group(3), m.group(4)
    if name not in ids:
        die('%s used in Item::initItems but not declared in item.h' % name)
    rows.append((cls, name, int(float(nut)), float(sat)))
if not rows: die('no food rows parsed out of Item::initItems()')

def ctor(cls, name, nut, sat):
    if cls == 'BowlFoodItem':
        return 'new BowlFoodItem(%d, %d, %gf, 0)' % (ids[name], nut, sat)
    if cls == 'SeedFoodItem':
        # ItemSeedFood extends ItemFood with the same pair; its extra useOn()
        # is a planting action, not part of eating, and the class needs the Tile
        # headers. Same nutrition/saturation fields, so FoodItem is faithful
        # for everything this test reads.
        return 'new FoodItem(%d, %d, %gf, false, 0)' % (ids[name], nut, sat)
    return 'new FoodItem(%d, %d, %gf, false, 0)' % (ids[name], nut, sat)

food_table = '\n'.join(
    '    { Item* f = %s; ITEMS[f->id] = f; ++FOOD_ROW_COUNT; }' % ctor(c, n, nu, s)
    for c, n, nu, s in rows)

# --- verbatim shipped bodies ------------------------------------------------
cls = need(r'class FoodStats \{.*?\n\};', hdr, 'FoodStats class in player.h')
food_cls = need(r'class FoodItem[^{]*\{.*?\n\};', fhdr, 'FoodItem class') + '\n'
food_cls += need(r'class BowlFoodItem[^{]*\{.*?\n\};', fhdr, 'BowlFoodItem class')

stats_body  = src[src.index('const float FoodStats::MAX_EXHAUSTION')
                  :src.index('void FoodStats::onUpdate')]
stats_body += '\n' + grab('FoodStats', 'setFoodLevel', 'void', src)
stats_body += '\n' + grab('FoodStats', 'setSaturationLevel', 'void', src)
stats_body += '\n' + grab('FoodStats', 'onUpdate', 'void', src)
# The Player::EXHAUSTION_* constants sit in that same slice; they need the whole
# Player header to compile and are not part of this proof.
stats_body = re.sub(r'const float Player::EXHAUSTION_\w+\s*=\s*[\d.]+f;\s*', '',
                    stats_body)

player_methods = '\n\n'.join([
    grab('Player', 'canEat',            'bool', src),
    grab('Player', 'startUsingItem',    'void', src),
    grab('Player', 'stopUsingItem',     'void', src),
    grab('Player', 'completeUsingItem', 'void', src),
    grab('Player', 'resetFoodStats',    'void', src),
    grab('Player', 'starve',            'bool', src),
    grab('Player', 'actuallyHurt',      'void', src),
    grab('Player', 'addExhaustion',     'void', src),
    grab('Player', 'hurt',              'bool', src),
])

mob_methods = '\n\n'.join([
    grab('Mob', 'hurt',                    'bool', mob),
    grab('Mob', 'actuallyHurt',            'void', mob),
    grab('Mob', 'getDamageAfterArmorAbsorb', 'int', mob),
    grab('Mob', 'heal',                    'void', mob),
    grab('Mob', 'isAlive',                 'bool', mob),
])

# The Peaceful refill from LocalPlayer::aiStep(), verbatim. Extracted so the
# test breaks if the shipped gate is edited -- including the `tickCount++` that
# makes the `% 10` meaningful.
# Anchored on the live `if` statement, not on the vanilla comment block above
# it -- the comment contains a copy of the same setFoodLevel() line, so a lazy
# match would stop inside the comment and extract nothing executable.
# The `tickCount++` is matched optionally and kept when present, so deleting it
# from aiStep() makes the extracted gate read a frozen counter and the cadence
# assertion fail -- instead of the extraction silently dropping the increment.
peaceful_block = need(
    r'\n\s*((?:tickCount\+\+;\s*)?'
    r'if \(level->getDifficulty\(\) == Difficulty::PEACEFUL &&'
    r'.*?foodStats\.setFoodLevel\(foodStats\.getFoodLevel\(\) \+ 1\);)',
    lp, 'the Peaceful refill block in LocalPlayer::aiStep()')
peaceful_block = peaceful_block.lstrip('\n')

food_methods = '\n\n'.join([
    grab('FoodItem',     'use',             'void', fsrc),
    grab('FoodItem',     'useTimeDepleted', 'void', fsrc),
    grab('BowlFoodItem', 'useTimeDepleted', 'void', fsrc),
])

TEST = r'''
static int fails=0, total=0;
static void ck(const char* n, bool c) {
  total++; if(!c){ fails++; printf("  FAIL %s\n", n); } else printf("  ok   %s\n", n);
}

// The pairs below are the literal 1.7.10 Item.java / ItemFood constructor
// arguments, written independently of item.cpp, so a transposed row in the
// shipped table shows up as a MISMATCH instead of passing.
struct FoodRow { const char* name; int id; int nut; float sat; };
static const FoodRow VANILLA_FOOD[] = {
  { "ITEM_APPLE",           ITEM_APPLE,           4, 0.3f },
  { "ITEM_BREAD",           ITEM_BREAD,           5, 0.6f },
  { "ITEM_MUSHROOM_STEW",   ITEM_MUSHROOM_STEW,   6, 0.6f },
  { "ITEM_PORKCHOP_COOKED", ITEM_PORKCHOP_COOKED, 8, 0.8f },
  { "ITEM_PORKCHOP_RAW",    ITEM_PORKCHOP_RAW,    3, 0.3f },
  { "ITEM_BEEF_COOKED",     ITEM_BEEF_COOKED,     8, 0.8f },
  { "ITEM_BEEF_RAW",        ITEM_BEEF_RAW,        3, 0.3f },
  { "ITEM_CHICKEN_COOKED",  ITEM_CHICKEN_COOKED,  6, 0.6f },
  { "ITEM_CHICKEN_RAW",     ITEM_CHICKEN_RAW,     2, 0.3f },
  { "ITEM_POTATO_BAKED",    ITEM_POTATO_BAKED,    5, 0.6f },
  { "ITEM_CARROT",          ITEM_CARROT,          3, 0.6f },
  { "ITEM_BEETROOT",        ITEM_BEETROOT,        1, 0.3f },
  { "ITEM_BEETROOT_SOUP",   ITEM_BEETROOT_SOUP,   6, 0.6f },
  { "ITEM_MELON",           ITEM_MELON,           2, 0.3f },
  { "ITEM_PUMPKIN_PIE",     ITEM_PUMPKIN_PIE,     8, 0.3f },
};
static const int N_VANILLA_FOOD = (int)(sizeof(VANILLA_FOOD)/sizeof(VANILLA_FOOD[0]));

// A plain Player, i.e. one whose level knows its difficulty and whose armour
// value the test sets directly.
static void mk(Player& p, Level& lvl, Inventory& inv, int difficulty) {
  p.level = &lvl; lvl.difficulty = difficulty;
  p.inventory = &inv;
}

int main() {
  buildFoodTable();

  printf("=== [1] exhaustion drains saturation BEFORE foodLevel ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(5.0f);
     int before=f.getFoodLevel(); float sb=f.getSaturationLevel();
     f.addExhaustion(4.5f);   // 1.7.10 drains only when exhaustion > 4.0
     f.tick(Difficulty::NORMAL, 20, 20);
     printf("     food %d->%d  sat %.2f->%.2f\n", before, f.getFoodLevel(), sb, f.getSaturationLevel());
     ck("saturation spent, food unchanged", f.getFoodLevel()==before && f.getSaturationLevel()<sb);
  }
  printf("=== [2] once saturation is empty, foodLevel drops ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(0.0f);
     f.addExhaustion(4.5f);
     f.tick(Difficulty::NORMAL, 20, 20);
     printf("     food -> %d\n", f.getFoodLevel());
     ck("foodLevel dropped by exactly 1", f.getFoodLevel()==19);
  }
  printf("=== [2b] exactly 4.0 exhaustion must NOT drain (vanilla uses > 4.0) ===\n");
  { FoodStats f; f.setFoodLevel(20); f.setSaturationLevel(5.0f);
    f.addExhaustion(4.0f); f.tick(Difficulty::NORMAL,20,20);
    ck("exactly 4.0 banks, no drain", f.getFoodLevel()==20 && f.getSaturationLevel()==5.0f);
    f.addExhaustion(0.01f); f.tick(Difficulty::NORMAL,20,20);
    ck("crossing 4.0 then drains", f.getSaturationLevel()<5.0f); }
  printf("=== [3] natural regen is gated at foodLevel >= 18 ===\n");
  {
     FoodStats a; a.setFoodLevel(17); a.setSaturationLevel(5.0f);
     int healed=0; for(int i=0;i<400;i++) if(a.tick(Difficulty::NORMAL,10,20)==FoodStats::ACT_HEAL) healed++;
     printf("     food=17 healed %d times in 400 ticks\n", healed);
     ck("no regen below 18", healed==0);
     FoodStats b; b.setFoodLevel(20); b.setSaturationLevel(20.0f);
     int h2=0; for(int i=0;i<400;i++) if(b.tick(Difficulty::NORMAL,10,20)==FoodStats::ACT_HEAL) h2++;
     printf("     food=20 healed %d times in 400 ticks\n", h2);
     ck("regen above 18 (expect 5 at 80-tick interval)", h2==5);
  }
  printf("=== [4] starvation: difficulty gate at foodLevel 0 ===\n");
  {
     struct { int d; int hp; bool want; const char* n; } cases[] = {
       {Difficulty::PEACEFUL, 5, false, "peaceful never starves"},
       {Difficulty::EASY,     20,true,  "easy starves above 10hp"},
       {Difficulty::EASY,     10,false, "easy stops at 10hp"},
       {Difficulty::NORMAL,   20,true,  "normal starves above 1hp"},
       {Difficulty::NORMAL,   1, false, "normal stops at 1hp"},
       {Difficulty::HARD,     1, true,  "hard starves to death"},
     };
     for(int i=0;i<6;i++) {
       FoodStats f; f.setFoodLevel(0); f.setSaturationLevel(0.0f);
       bool got=false;
       for(int t=0;t<200;t++) if(f.tick(cases[i].d, cases[i].hp, 20)==FoodStats::ACT_STARVE) {got=true;break;}
       printf("     %-26s want=%-5s got=%-5s\n", cases[i].n, cases[i].want?"yes":"no", got?"yes":"no");
       ck(cases[i].n, got==cases[i].want);
     }
  }
  printf("=== [5] addStats: food and saturation bookkeeping ===\n");
  { FoodStats f; f.setFoodLevel(10); f.setSaturationLevel(0.0f);
     f.addStats(8, 0.8f);
     printf("     after beef(8,0.8): food=%d sat=%.2f\n", f.getFoodLevel(), f.getSaturationLevel());
     ck("food = 18", f.getFoodLevel()==18);
     ck("sat = min(8*0.8*2, food) = 12.8", fabsf(f.getSaturationLevel()-12.8f)<0.01f);
     f.addStats(8,0.8f);
     printf("     after second beef: food=%d sat=%.2f\n", f.getFoodLevel(), f.getSaturationLevel());
     ck("food clamps at 20", f.getFoodLevel()==20);
     ck("sat clamps to foodLevel", f.getSaturationLevel()<=20.0f);
  }

  printf("=== [6] eating: one item, nutrition, saturation, NO free heal ===\n");
  {
     // Real Player::completeUsingItem -> real FoodItem::useTimeDepleted ->
     // real FoodStats::addStats. Half hunger AND hurt, so the old
     // heal(nutrition) bug in useTimeDepleted() would be unmissable.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 5;
     p.foodStats.setFoodLevel(10); p.foodStats.setSaturationLevel(0.0f);

     inv.sel = ItemInstance(ITEM_BEEF_COOKED, 3, 0);
     p.item  = inv.sel;                       // the stack the Player is "using"
     p.completeUsingItem();

     printf("     beef from a stack of 3: food=%d sat=%.2f stack=%d healCalls=%d\n",
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel(),
            (int)inv.sel.count, p.healCalls);
     ck("foodLevel 10 + 8 = 18", p.foodStats.getFoodLevel()==18);
     ck("saturation = 8*0.8*2 = 12.8", fabsf(p.foodStats.getSaturationLevel()-12.8f)<0.01f);
     ck("exactly one item left the stack", inv.sel.count==2 && inv.sel.id==ITEM_BEEF_COOKED);
     ck("no slot operation fired while the stack survived",
        inv.consumeCalls==0 && inv.replaceCalls==0);
     ck("eating did NOT heal instantly", p.healCalls==0 && p.health==5);

     // Eat the last one of the stack: now the slot itself must be consumed.
     inv.sel = ItemInstance(ITEM_BEEF_COOKED, 1, 0);
     p.item  = inv.sel;
     p.completeUsingItem();
     printf("     last beef: stack isNull=%s consumeSelected calls=%d food=%d\n",
            inv.sel.isNull() ? "yes" : "no", inv.consumeCalls, p.foodStats.getFoodLevel());
     ck("emptied stack goes through consumeSelected exactly once",
        inv.consumeCalls==1 && inv.sel.isNull());
     ck("food clamps at 20, never above", p.foodStats.getFoodLevel()==20);
     ck("still no instant heal", p.healCalls==0);

     // 1.7.10 ItemSoup.onItemUseFinish(): the bowl comes back.
     inv.sel = ItemInstance(ITEM_MUSHROOM_STEW, 1, 0);
     p.item  = inv.sel;
     p.foodStats.setFoodLevel(4); p.foodStats.setSaturationLevel(0.0f);
     p.completeUsingItem();
     printf("     stew: replaced with id=%d (bowl=%d) calls=%d food=%d sat=%.2f\n",
            (int)inv.replacedId, (int)ITEM_BOWL, inv.replaceCalls,
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel());
     ck("stew returns a bowl via replaceSelected",
        inv.replaceCalls==1 && inv.replacedId==ITEM_BOWL);
     ck("stew adds 6 food", p.foodStats.getFoodLevel()==10);
     ck("stew adds 6*0.6*2 = 7.2 saturation",
        fabsf(p.foodStats.getSaturationLevel()-7.2f)<0.01f);
  }

  printf("=== [7] the can-eat gate is 1.7.10's (foodLevel < 20, not health) ===\n");
  {
     // "started eating" is observed through the real observable: the port sets
     // Player::useItemDuration from getMaxUseDuration() only when the gate lets
     // the use through. A hand-kept call counter would be a fake assertion.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL);
     FoodItem apple(ITEM_APPLE, 4, 0.3f, false, 0);
     FoodItem gapple(ITEM_APPLE, 4, 0.3f, false, 0);
     gapple.setAlwaysEdible();

     // The classic 1.7.10 case: full hunger but badly hurt -> still refuses.
     p.foodStats.setFoodLevel(20); p.foodStats.setSaturationLevel(20.0f);
     p.health = 3;
     inv.sel = ItemInstance(ITEM_APPLE, 1, 0);
     p.stopUsingItem();
     apple.use(&inv.sel, &p, 0);
     printf("     food=20 health=3: useItemDuration=%d\n", p.useItemDuration);
     ck("1.7.10 refuses to eat at foodLevel 20 even when damaged",
        p.useItemDuration==0 && !p.isUsingItem());

     gapple.use(&inv.sel, &p, 0);
     printf("     food=20 alwaysEdible: useItemDuration=%d\n", p.useItemDuration);
     ck("alwaysEdible bypasses the full-hunger gate", p.useItemDuration==FoodItem::EAT_TICKS);
     ck("eating takes FoodItem::EAT_TICKS = 32 ticks", p.useItemDuration==32);
     ck("the Player is now using the stack", p.isUsingItem());

     // Re-pressing use on the same stack must not restart the 32-tick timer.
     p.useItemDuration = 10;
     apple.use(&inv.sel, &p, 0);
     printf("     re-use mid-bite: duration=%d\n", p.useItemDuration);
     ck("re-pressing use does not reset the eat timer", p.useItemDuration==10);

     // One point short of full: allowed, from a clean state.
     p.stopUsingItem();
     p.foodStats.setFoodLevel(19); p.foodStats.setSaturationLevel(0.0f);
     apple.use(&inv.sel, &p, 0);
     printf("     food=19: useItemDuration=%d\n", p.useItemDuration);
     ck("foodLevel 19 may eat", p.useItemDuration==FoodItem::EAT_TICKS);

     // Full hunger AND full health: 1.7.10 still refuses (no health test).
     p.stopUsingItem();
     p.foodStats.setFoodLevel(20); p.health = 20;
     apple.use(&inv.sel, &p, 0);
     ck("full hunger + full health refuses too", p.useItemDuration==0);

     // Creative. 1.7.10 EntityPlayer.canEat() is
     //   ignoreHunger || capabilities.allowEdit && foodStats.needFood()
     // and ItemInWorldManager.setGameType() clears allowEdit for CREATIVE, so a
     // creative player cannot eat even at foodLevel 0 -- the port's explicit
     // isCreative() check lands on the same answer.
     GameMode creative; creative.creative = true; g_gameMode = &creative;
     p.stopUsingItem();
     p.foodStats.setFoodLevel(5); p.foodStats.setSaturationLevel(0.0f);
     apple.use(&inv.sel, &p, 0);
     printf("     creative at food=5: duration=%d\n", p.useItemDuration);
     ck("creative cannot eat, matching 1.7.10's cleared allowEdit",
        p.useItemDuration==0);
     g_gameMode = 0;
  }

  printf("=== [8] the shipped nutrition/saturation table ===\n");
  {
     bool allOk = true;
     for (int i = 0; i < N_VANILLA_FOOD; ++i) {
        Item* it = ITEMS[VANILLA_FOOD[i].id];
        FoodItem* f = (it && it->isFood()) ? (FoodItem*)it : 0;
        if (!f) {
            printf("     %-20s MISSING from the food table\n", VANILLA_FOOD[i].name);
            allOk = false; continue;
        }
        bool ok = f->getNutrition()==VANILLA_FOOD[i].nut &&
                  fabsf(f->getSaturationModifier()-VANILLA_FOOD[i].sat)<0.001f;
        printf("     %-20s ship %d/%.2f  want %d/%.2f  %s\n",
               VANILLA_FOOD[i].name, f->getNutrition(), f->getSaturationModifier(),
               VANILLA_FOOD[i].nut, VANILLA_FOOD[i].sat, ok?"ok":"MISMATCH");
        if (!ok) allOk = false;
     }
     ck("every sampled food matches the 1.7.10 Item.java pair", allOk);
     printf("     shipped food rows: %d (Item::initItems declares %d)\n",
            FOOD_ROW_COUNT, EXPECTED_FOOD_ROWS);
     ck("every food row in Item::initItems() was reached",
        FOOD_ROW_COUNT==EXPECTED_FOOD_ROWS);
  }

  printf("=== [9] starvation reaches the PLAYER on the 1.7.10 cadence ===\n");
  {
     // Real FoodStats::onUpdate -> real Player::starve -> real Player::hurt ->
     // real Mob::hurt -> real Player::actuallyHurt. 80 ticks == 1 HP per 4 s.
     Level lvl; Inventory inv;
     struct Case { int d; int hp0; int ticks; int hits; int hp; int first; const char* n; };
     const Case cases[] = {
       { Difficulty::NORMAL,   20, 400,  5, 15,  80, "normal 20hp: 1 HP per 80 ticks" },
       { Difficulty::NORMAL,   20,  79,  0, 20,  -1, "normal: nothing before tick 80" },
       { Difficulty::NORMAL,   20,  80,  1, 19,  80, "normal: exactly at tick 80" },
       { Difficulty::PEACEFUL, 20, 400,  0, 20,  -1, "peaceful: never starves" },
       { Difficulty::EASY,     20, 900, 10, 10,  80, "easy floors at 10 HP" },
       { Difficulty::HARD,      3, 400,  3,  0,  80, "hard starves to 0 HP (death)" },
     };
     const int N = (int)(sizeof(cases)/sizeof(cases[0]));
     for (int i = 0; i < N; ++i) {
        Player p; mk(p, lvl, inv, cases[i].d); p.health = cases[i].hp0;
        p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
        int first = -1;
        for (int t = 1; t <= cases[i].ticks; ++t) {
            if (!p.isAlive()) break;
            // LocalPlayer::aiStep() runs these three decrements before the
            // hunger tick, which is what lets the 20-tick invulnerability
            // window close long before the next 80-tick starvation tick.
            if (p.attackTime > 0)       p.attackTime--;
            if (p.hurtTime > 0)         p.hurtTime--;
            if (p.invulnerableTime > 0) p.invulnerableTime--;
            int before = p.hitCount;
            p.foodStats.onUpdate(&p);
            if (p.hitCount != before && first < 0) first = t;
        }
        printf("     %-34s hits=%-2d hp=%-2d firstTick=%d\n",
               cases[i].n, p.hitCount, p.health, first);
        char buf[160];
        snprintf(buf, sizeof(buf), "%s [hits]", cases[i].n);
        ck(buf, p.hitCount == cases[i].hits);
        snprintf(buf, sizeof(buf), "%s [hp]", cases[i].n);
        ck(buf, p.health == cases[i].hp);
        snprintf(buf, sizeof(buf), "%s [first tick]", cases[i].n);
        ck(buf, first == cases[i].first);
     }
  }

  printf("=== [9b] hunger reaching 0 through the drain then starves ===\n");
  {
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 20;
     p.foodStats.setFoodLevel(1); p.foodStats.setSaturationLevel(0.0f);
     p.foodStats.addExhaustion(4.5f);
     p.foodStats.onUpdate(&p);
     printf("     food 1 with 4.5 exhaustion -> %d\n", p.foodStats.getFoodLevel());
     ck("food hit 0 on its own", p.foodStats.getFoodLevel()==0);
     ck("no damage on the transition tick", p.hitCount==0);
     for (int t = 0; t < 80; ++t) p.foodStats.onUpdate(&p);
     printf("     after 80 more ticks: hits=%d hp=%d\n", p.hitCount, p.health);
     ck("starvation fires 80 ticks after the bar emptied",
        p.hitCount==1 && p.health==19);
  }

  printf("=== [9c] starvation bypasses armour, like DamageSource.starve ===\n");
  {
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::NORMAL); p.health = 20;
     p.armorPoints = 20;                  // full diamond: 25-20 = 5/25 soak
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     for (int t = 0; t < 80; ++t) p.foodStats.onUpdate(&p);
     printf("     armour=20 first starve tick: hp=%d (raw damage 1)\n", p.health);
     ck("20 armour points still take a full 1 HP", p.health==19);
     ck("armour takes no durability from starvation", p.armorHurtCalls==0);

     // Control: the identical mob-scale hit going through Mob::hurt() normally
     // must still be reduced by armour, otherwise the assertion above proves
     // nothing about the bypass.
     Player q; mk(q, lvl, inv, Difficulty::NORMAL); q.health = 20;
     q.armorPoints = 20;
     q.hurt(0, 4);
     printf("     control (same hit through hurt()): hp=%d armorHurtCalls=%d\n",
            q.health, q.armorHurtCalls);
     ck("normal damage IS still soaked and wears armour",
        q.health==20 && q.armorHurtCalls==1);

     // And the flag must not leak: a hit after a starve tick is soaked again.
     Player r; mk(r, lvl, inv, Difficulty::NORMAL); r.health = 20;
     r.armorPoints = 20;
     r.foodStats.setFoodLevel(0); r.foodStats.setSaturationLevel(0.0f);
     for (int t = 1; t <= 80; ++t) {
        if (r.invulnerableTime > 0) r.invulnerableTime--;
        r.foodStats.onUpdate(&r);
     }
     int hpAfterStarve = r.health;        // 19: the bypass did land
     r.armorHurtCalls = 0;
     r.invulnerableTime = 0;              // a fresh hit, not the same window
     r.hurt(0, 4);
     printf("     after a starve tick (%d hp), a 4-damage hit: hp=%d armorHurtCalls=%d\n",
            hpAfterStarve, r.health, r.armorHurtCalls);
     ck("piercingArmor does not leak into the next hit",
        hpAfterStarve==19 && r.health==hpAfterStarve && r.armorHurtCalls==1);
  }

  printf("=== [9d] Peaceful refills hunger 1 point per 10 ticks ===\n");
  {
     // peacefulTick() is the shipped LocalPlayer::aiStep() block, extracted
     // verbatim by the generator. With tickCount frozen (this port never puts
     // the player into Level::entities, so Entity::baseTick() never ran and the
     // counter sat at 0) the gate is `0 % 10` and the bar refills every tick:
     // 0 -> 20 in 20 ticks instead of 200.
     Level lvl; Inventory inv;
     Player p; mk(p, lvl, inv, Difficulty::PEACEFUL);
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     int ticks = 0;
     while (p.foodStats.getFoodLevel() < 20) {
        p.peacefulTick();
        ticks++;
        if (ticks > 5000) break;
     }
     printf("     peaceful 0 -> 20 food in %d ticks\n", ticks);
     ck("Peaceful refill takes 200 ticks (20 points x 10 ticks)", ticks==200);
  }

  printf("=== [9e] starvation must not charge hunger exhaustion ===\n");
  {
     // 1.7.10 DamageSource.starve zeroes hungerDamage, so the starvation tick
     // must not bank exhaustion -- charging it leaves the first meal after a
     // famine paying off a debt the famine created.
     Level lvl; Inventory inv;

     Player a; mk(a, lvl, inv, Difficulty::NORMAL); a.health = 20;
     a.foodStats.setFoodLevel(0); a.foodStats.setSaturationLevel(0.0f);
     for (int t = 1; t <= 800; ++t) {       // ten starve ticks
        if (a.invulnerableTime > 0) a.invulnerableTime--;
        a.foodStats.onUpdate(&a);
     }
     printf("     800 starve ticks: exh=%.2f (10 hits x 0.3 would be 3.00)\n",
            a.foodStats.getExhaustionLevel());
     ck("starvation banks no exhaustion", a.foodStats.getExhaustionLevel()==0.0f);
     ck("but it did land ten hits", a.hitCount==10);

     // Control: ordinary damage still charges 0.3, otherwise the assertion
     // above would hold even if the charge were deleted outright.
     Player b; mk(b, lvl, inv, Difficulty::NORMAL); b.health = 20;
     b.hurt(0, 4);
     printf("     ordinary 4-damage hit: exh=%.2f\n", b.foodStats.getExhaustionLevel());
     ck("ordinary damage still charges 0.3 exhaustion",
        fabsf(b.foodStats.getExhaustionLevel()-0.3f)<0.001f);
  }

  printf("=== [10] death -> respawn reset of the hunger state ===\n");
  {
     // 1.7.10 respawns you as a brand-new EntityPlayer, so hunger/saturation
     // come back at the FoodStats constructor defaults. This port reuses the
     // same LocalPlayer across a death, so Player::resetFoodStats() does it --
     // otherwise a player who starved respawns at 0 food and walks straight
     // back to the Normal 1 HP starvation floor with an empty inventory.
     Player p;
     p.foodStats.setFoodLevel(0); p.foodStats.setSaturationLevel(0.0f);
     p.foodStats.addExhaustion(4.0f);
     p.resetFoodStats();
     printf("     respawn stats: food=%d sat=%.2f exh=%.2f\n",
            p.foodStats.getFoodLevel(), p.foodStats.getSaturationLevel(),
            p.foodStats.getExhaustionLevel());
     ck("food back to 20", p.foodStats.getFoodLevel()==20);
     ck("saturation back to the 1.7.10 default 5.0",
        p.foodStats.getSaturationLevel()==5.0f);
     ck("exhaustion cleared", p.foodStats.getExhaustionLevel()==0.0f);
     ck("no starvation damage right after respawn",
        p.foodStats.tick(Difficulty::NORMAL, 20, 20)==FoodStats::ACT_NONE);
     // A partial food level must not leak into the next life either.
     p.foodStats.setFoodLevel(3); p.foodStats.setSaturationLevel(1.0f);
     p.resetFoodStats();
     ck("reset works from any prior state, not just 0",
        p.foodStats.getFoodLevel()==20 && p.foodStats.getSaturationLevel()==5.0f);
  }

  printf("\n=== RESULT: %d passed, %d failed, %d total ===\n", total-fails, fails, total);
  return fails?1:0;
}
'''

STUBS = r'''@@IDS@@
#include <cstdio>
#include <cmath>

class Player;
class CompoundTag;
struct World;
struct ItemInstance;
struct Inventory;
class Entity;
class Item;

// ---- engine shape only ----------------------------------------------------
// Difficulty mirrors world/difficulty.h, which only adds `extern int g_difficulty`.
struct Difficulty { static const int PEACEFUL=0,EASY=1,NORMAL=2,HARD=3; };

// Only getDifficulty() and the sound calls are reachable from the code under
// test; audio is deliberately not modelled.
struct Level {
    int difficulty;
    bool isClientSide = false;
    int getDifficulty() const { return difficulty; }
    void playSound(::Entity*, const char*, float, float) const {}
    void playSound(float, float, float, const char*, float, float) const {}
};

// Same fields and predicates as world/item/item_instance.h for the members
// FoodItem/completeUsingItem touch.
// `Item*` cannot be forward-declared usefully before Item exists, so
// getItem() is defined after the Item/ITEMS block below; the struct only
// declares it here.
struct ItemInstance {
    short id, count, data;
    ItemInstance() : id(0), count(0), data(0) {}
    ItemInstance(short i, short c, short d) : id(i), count(c), data(d) {}
    bool isNull() const { return id == 0 || count <= 0; }
    void setNull() { id = 0; count = 0; data = 0; }
    bool matches(const ItemInstance* o) const { return o && id == o->id && data == o->data; }
    Item* getItem() const;                 // world/item/item_instance.cpp
};

struct GameMode {
    bool creative;
    GameMode() : creative(false) {}
    bool isCreative() { return creative; }
};
static const float EXHAUSTION_DAMAGE = @@EXH_DAMAGE@@f;  // Player::EXHAUSTION_DAMAGE

static GameMode* g_gameMode = 0;
static Level g_level;


// Entity is only a knockback source / score recipient / sound anchor here.
// Only the three EntityTypes values Player::hurt() compares against; the
// numbers are substituted from world/entity/entity_types.h by the generator.
struct EntityTypes {
    enum { BaseEnemy = @@ET_BASE_ENEMY@@, IdArrow = @@ET_ID_ARROW@@ };
};

class Entity {
public:
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int entityId = 0;
    int tickCount = 0;                    // Entity::tickCount
    virtual ~Entity() {}
    virtual bool isMob() { return false; }
    virtual int  getCreatureBaseType() const { return 0; }
    bool isEntityType(int type) { return getEntityTypeId() == type; }
    virtual int  getEntityTypeId() const { return 0; }
    virtual void awardKillScore(Entity*, int) {}
};

// 1.7.10's Mob uses this to turn atan2's radians into degrees.
static const float MOB_RADDEG = 180.0f / 3.14159265f;

// The real Mob's RNG; only nextFloat()/nextInt() are reached.
struct Random {
    unsigned int seed;
    Random() : seed(12345u) {}
    void setSeed(unsigned int s) { seed = s; }
    int nextInt(int n) { next(); return n > 0 ? (int)(seed % (unsigned)n) : 0; }
    float nextFloat() { next(); return (seed & 0xFFFFFF) / (float)0x1000000; }
    void next() { seed = seed * 1103515245u + 12345u; }
};

@@FOODSTATS_CLASS@@

// ---------------------------------------------------------------------------
// Mob: the fields and the *cosmetic* helpers the shipped Mob::hurt() calls.
// hurt/actuallyHurt/getDamageAfterArmorAbsorb/heal/isAlive below are the real
// bodies, so the damage arithmetic under test is the shipped arithmetic.
// ---------------------------------------------------------------------------
class Mob : public Entity {
public:
    static Random sharedRandom;
    Level* level = 0;
    int health = 20, lastHealth = 20, lastHurt = 0;
    int hurtTime = 0, hurtDuration = 0, deathTime = 0, attackTime = 0;
    int invulnerableDuration = 20, invulnerableTime = 0;
    int dmgSpill = 0, noActionTime = 0, airSupply = 300, onFire = 0;
    float hurtDir = 0.0f, walkAnimSpeed = 0.0f, yRot = 0.0f;
    bool removed = false;
    int armorPoints = 0;
    int armorHurtCalls = 0;
    int deathCalls = 0;

    virtual int  getMaxHealth() { return 20; }
    virtual int  getArmorValue() { return armorPoints; }
    virtual void hurtArmor(int) { armorHurtCalls++; }
    virtual bool isBaby() { return false; }
    virtual int  getDeathLoot() { return 0; }
    virtual void dropDeathLoot() {}
    virtual void spawnAtLocation(int, int) {}

    // AI/audio/knockback side effects of Mob::hurt(); all cosmetic, none of them
    // observable in the assertions.
    void setLastHurtByMob(Mob*) {}
    void markHurt() {}
    void knockback(Entity*, int, float, float) {}
    const char* getHurtSound()  { return "random.hurt"; }
    const char* getDeathSound() { return "random.hurt"; }
    float getSoundVolume() { return 1.0f; }
    float getVoicePitch()  { return 1.0f; }
    void die(Entity*)      { deathCalls++; }

    // Incremented by Mob::hurt() when a hit lands, so the harness can tell the
    // 80-tick cadence apart from the damage value.
    // Bumped by the wrapper emitted below around the shipped Mob::hurt(), so
    // the harness can count landed hits without editing the extracted body.
    int hitCount = 0;

    bool hurtImpl(Entity* source, int dmg);   // the shipped Mob::hurt() body
    virtual bool hurt(Entity* source, int dmg);
    virtual void actuallyHurt(int dmg);
    int  getDamageAfterArmorAbsorb(int damage);
    void heal(int amount);
    bool isAlive();
};
Random Mob::sharedRandom;

class Item {
public:
    const short id;
    int maxStackSize;
    Item(short i) : id(i), maxStackSize(64) {}
    virtual ~Item() {}
    virtual bool isFood() const { return false; }
    virtual int  getIcon(short) const { return 0; }
    virtual void use(ItemInstance*, Player*, World*) {}
    virtual int  getMaxUseDuration() const { return 0; }
    virtual void useTimeDepleted(ItemInstance*, Player*) {}
    virtual int  getUseAnimation() const { return 0; }
};

@@FOOD_CLASS@@

// A recording model of the three Inventory operations completeUsingItem()
// chooses between, with world/inventory/inventory.cpp's semantics for each:
// this is what distinguishes "the stack lost one item" from "the slot emptied".
struct Inventory {
    ItemInstance sel;
    int consumeCalls, replaceCalls;
    short replacedId;
    Inventory() : consumeCalls(0), replaceCalls(0), replacedId(0) {}
    ItemInstance* getSelected() { return &sel; }
    // world/inventory/inventory.cpp: --count, and clearSlot() when it hits 0.
    void consumeSelected() { consumeCalls++; if (--sel.count <= 0) sel.setNull(); }
    bool replaceSelected(short id, unsigned char data) {
        replaceCalls++; replacedId = id;
        sel = ItemInstance(id, 1, (short)data);
        return true;
    }
};

// The shipped food rows, rebuilt as real FoodItem objects so test [8] reads
// their nutrition/saturation back through the public accessors.
static Item* ITEMS[4096];
static int FOOD_ROW_COUNT = 0;
static const int EXPECTED_FOOD_ROWS = @@NROWS@@;
static inline void buildFoodTable() {
@@FOOD_TABLE@@
}

// world/item/item_instance.cpp: Item::items[id], bounds-checked.
inline Item* ItemInstance::getItem() const {
    return (id >= 0 && id < 4096) ? ITEMS[id] : 0;
}

// ---------------------------------------------------------------------------
// Player: the real food/damage code needs these members to exist. heal() counts
// calls so "eating healed instantly" is detectable; hurt() counts starvation
// ticks reaching the player. Everything else is a test knob.
// ---------------------------------------------------------------------------
class Player : public Mob {
public:
    FoodStats foodStats;
    ItemInstance item;
    int useItemDuration = 0;
    Inventory* inventory = 0;
    int healCalls = 0, hurtCalls = 0;
    int getEnchantProtection() const { return 0; }
    bool sleeping = false;
    bool piercingArmor = false;

    FoodStats& getFoodStats() { return foodStats; }
    bool isUsingItem() const { return !item.isNull(); }
    int  getMaxHealth() { return 20; }
    bool isSleeping() const { return sleeping; }
    void stopSleepInBed(bool, bool) {}
    void spawnEatParticles(const ItemInstance*, int) {}   // renderer + audio only

    void heal(int n) { healCalls++; Mob::heal(n); }
    // The real Player::hurt() is spliced in below; starveHits is bumped from
    // Mob::hurt's own exit so the 80-tick cadence is observable.

    bool canEat(bool ignoreHunger) const;
    void startUsingItem(const ItemInstance& used, int duration);
    void stopUsingItem();
    void completeUsingItem();
    void resetFoodStats();
    void addExhaustion(float e);
    virtual bool hurt(Entity* source, int dmg);
    bool starve(int dmg);
    void actuallyHurt(int dmg);

    // The real LocalPlayer::aiStep() Peaceful block, extracted verbatim by the
    // generator; `tickCount` and `foodStats` are the two members it touches.
    void peacefulTick();
};
@@PEACEFUL_FN@@
'''

prog = STUBS
# The shipped bodies use the project's own ITEM_* spellings (e.g. ITEM_BOWL in
# BowlFoodItem::useTimeDepleted), so define those, not renamed copies.
prog = prog.replace('@@IDS@@',
    '\n'.join('#define %s %d' % (n, v) for n, v in sorted(ids.items())))
prog = prog.replace('@@FOODSTATS_CLASS@@', cls)
prog = prog.replace('@@FOOD_CLASS@@', food_cls)
prog = prog.replace('@@FOOD_TABLE@@', food_table)
prog = prog.replace('@@EXH_DAMAGE@@', exh_damage)
prog = prog.replace('@@ET_BASE_ENEMY@@', et_base_enemy)
prog = prog.replace('@@ET_ID_ARROW@@', et_id_arrow)
prog = prog.replace('@@PEACEFUL_BLOCK@@', peaceful_block)
prog = prog.replace('@@NROWS@@', str(len(rows)))
prog = prog.replace('@@PEACEFUL_FN@@',
    '\nvoid Player::peacefulTick() {\n'
    '    if (!isAlive()) return;\n'
    '    foodStats.onUpdate(this);\n'
    + peaceful_block + '\n}\n')

# Wrap the verbatim Mob::hurt() in a counter: the shipped body is called
# unchanged as Mob::hurtImpl(), and the wrapper only records the return value.
mob_methods = mob_methods.replace('bool Mob::hurt(Entity* source, int dmg) {',
                                  'bool Mob::hurtImpl(Entity* source, int dmg) {')
mob_methods += ('\n\nbool Mob::hurt(Entity* source, int dmg) {\n'
                '    bool hit = hurtImpl(source, dmg);\n'
                '    if (hit) hitCount++;\n'
                '    return hit;\n}\n')

prog += ('\n\n' + mob_methods + '\n\n' + stats_body + '\n\n'
         + player_methods + '\n\n' + food_methods + '\n' + TEST)

cpp = os.path.join(HERE, 'food_test.cpp')
open(cpp, 'w').write(prog)
exe = os.path.join(HERE, 'food_test')
subprocess.check_call(['g++', '-std=c++11', '-O1', '-Wall', '-o', exe, cpp])

print('food rows rebuilt from Item::initItems(): %d' % len(rows))
sys.exit(subprocess.call([exe]))
