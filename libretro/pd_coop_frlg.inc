/* Co-op on FireRed / LeafGreen (Capsule): trades only, the joined battles are Emerald's. A struct coop_api whose battle calls
 * all refuse (no install, no link battle, no story join) and whose trade calls - the free field, the partner's START menu, the
 * Pokémon written in with the Pokédex's SEEN / CAUGHT, the trade evolution, the save - are the FireRed engine's own functions,
 * called through pk_call. Every address and each callee's CRC is the cart's own (pd_coop_frlg_gen.h, scripts/gen_coop_frlg.py:
 * English FireRed / LeafGreen 1.0, French FireRed). Included by pd_coop_battle.inc. GPL-3.0. */

#include "pd_coop_frlg_gen.h"

static const struct frlg_cart *frlg; /* the running cart's (set by cb_api) */
static pk_coop_call_fn frlgCall;
static pk_coop_cap_fn frlgCap;

#define FRLG_MAIN_CALLBACK2 4u
#define FRLG_MAIN_IN_BATTLE 0x439u /* bit 1 (bit 0 is oamLoadDisabled: include/main.h) */
#define FRLG_FADE_ACTIVE 7u        /* gPaletteFade.active: bit 7 of the byte at +7 */
#define FRLG_TASK_SIZE 0x28u
#define FRLG_TASK_IS_ACTIVE 4u
#define FRLG_SCRATCH 0x0203FC00u /* EWRAM past the game's last symbol (malloc's, 0x0203FB88) and below PC anywhere's 0x0203FD00 */
#define FRLG_MON_SIZE 100u
#define FRLG_MON_DATA_SPECIES 11u
#define FRLG_FLAG_SET_SEEN 2u
#define FRLG_FLAG_SET_CAUGHT 3u
#define FRLG_EVO_MODE_TRADE 1u
#define FRLG_SAVE_STEPS 100000000L
#define FRLG_CALL_FAILED 0xFFFFFFFFu

static bool frlg_fn_ok(struct mCore *c, uint32_t fn, uint32_t crc) {
  uint8_t code[32];
  for (int b = 0; b < 32; b++)
    code[b] = (uint8_t)c->busRead8(c, fn + (uint32_t)b);
  uint32_t r = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) {
    r ^= code[i];
    for (int k = 0; k < 8; k++)
      r = (r >> 1) ^ (0xEDB88320u & (0u - (r & 1u)));
  }
  return ~r == crc;
}

static bool frlg_call(struct mCore *c, uint32_t fn, uint32_t crc, uint32_t a, uint32_t b, uint32_t d, uint32_t e, uint32_t *r0) {
  if (!frlgCall || !frlg_fn_ok(c, fn, crc))
    return false;
  const uint32_t args[4] = {a, b, d, e};
  uint32_t r = frlgCall(c, fn, args);
  if (r0)
    *r0 = r;
  return r != FRLG_CALL_FAILED;
}
#define FRLG_CALL(fn, a, b, d, e, r0) frlg_call(core_, frlg->fn, frlg->crc_##fn, a, b, d, e, r0)

/* On the field, free: the overworld's callback, controls not locked, no fade, no battle, not the quest log's replay. */
static int frlg_free_field(struct mCore *core_) {
  if (!core_ || !frlg)
    return 0;
  if (((uint32_t)core_->busRead32(core_, frlg->gMain + FRLG_MAIN_CALLBACK2) & ~1u) != frlg->CB2_Overworld)
    return 0;
  if (core_->busRead8(core_, frlg->sLockFieldControls))
    return 0;
  if (core_->busRead8(core_, frlg->gPaletteFade + FRLG_FADE_ACTIVE) & 0x80)
    return 0;
  if (core_->busRead8(core_, frlg->gMain + FRLG_MAIN_IN_BATTLE) & 2)
    return 0;
  uint8_t ql = (uint8_t)core_->busRead8(core_, frlg->gQuestLogState);
  return ql != 2 && ql != 3;
}

/* Free, or at the START menu's top level (its task running, its callback the menu's own input handler). */
static int frlg_partner_free(struct mCore *core_) {
  if (frlg_free_field(core_))
    return 1;
  if (!core_ || !frlg)
    return 0;
  if (((uint32_t)core_->busRead32(core_, frlg->gMain + FRLG_MAIN_CALLBACK2) & ~1u) != frlg->CB2_Overworld ||
      (core_->busRead8(core_, frlg->gPaletteFade + FRLG_FADE_ACTIVE) & 0x80) ||
      (core_->busRead8(core_, frlg->gMain + FRLG_MAIN_IN_BATTLE) & 2) ||
      ((uint32_t)core_->busRead32(core_, frlg->sStartMenuCallback) & ~1u) != frlg->StartCB_HandleInput)
    return 0;
  for (uint32_t t = 0; t < 16; t++) {
    uint32_t task = frlg->gTasks + t * FRLG_TASK_SIZE;
    if (core_->busRead8(core_, task + FRLG_TASK_IS_ACTIVE) &&
        ((uint32_t)core_->busRead32(core_, task) & ~1u) == frlg->Task_StartMenuHandleInput)
      return 1;
  }
  return 0;
}

/* The other's record into this party slot: the Pokédex first (SEEN / CAUGHT, nothing changed if the game can't be called). */
static int frlg_trade_mon(struct mCore *core_, int slot, const uint8_t *mon) {
  if (!frlg_free_field(core_))
    return -1;
  uint32_t count = core_->busRead8(core_, frlg->gPlayerPartyCount);
  if (slot < 0 || (uint32_t)slot >= count || slot >= 6)
    return 0;
  uint8_t backup[FRLG_MON_SIZE];
  for (uint32_t i = 0; i < FRLG_MON_SIZE; i++)
    backup[i] = (uint8_t)core_->busRead8(core_, FRLG_SCRATCH + i);
  for (uint32_t i = 0; i < FRLG_MON_SIZE; i++)
    core_->busWrite8(core_, FRLG_SCRATCH + i, mon[i]);
  uint32_t species = 0, nat = 0;
  bool ok = FRLG_CALL(GetMonData2, FRLG_SCRATCH, FRLG_MON_DATA_SPECIES, 0, 0, &species) && (species &= 0xFFFFu) >= 1 &&
            species <= 411 && FRLG_CALL(SpeciesToNationalPokedexNum, species, 0, 0, 0, &nat);
  for (uint32_t i = 0; i < FRLG_MON_SIZE; i++)
    core_->busWrite8(core_, FRLG_SCRATCH + i, backup[i]);
  if (!ok)
    return -1;
  nat &= 0xFFFFu;
  FRLG_CALL(GetSetPokedexFlag, nat, FRLG_FLAG_SET_SEEN, 0, 0, NULL);
  FRLG_CALL(GetSetPokedexFlag, nat, FRLG_FLAG_SET_CAUGHT, 0, 0, NULL);
  const uint32_t at = frlg->gPlayerParty + (uint32_t)slot * FRLG_MON_SIZE;
  for (uint32_t i = 0; i < FRLG_MON_SIZE; i++)
    core_->busWrite8(core_, at + i, mon[i]);
  return 1;
}

/* A trade evolution: gCB2_AfterEvolution = CB2_ReturnToField, then the game's own scene. 0 = nothing to evolve into. */
static int frlg_evolve_trade(struct mCore *core_, int slot) {
  if (!frlg_free_field(core_))
    return -1;
  uint32_t count = core_->busRead8(core_, frlg->gPlayerPartyCount);
  if (slot < 0 || (uint32_t)slot >= count || slot >= 6)
    return 0;
  const uint32_t mon = frlg->gPlayerParty + (uint32_t)slot * FRLG_MON_SIZE;
  uint32_t target = 0;
  if (!FRLG_CALL(GetEvolutionTargetSpecies, mon, FRLG_EVO_MODE_TRADE, 0, 0, &target))
    return -1;
  target &= 0xFFFFu;
  if (!target)
    return 0;
  if (!frlg_fn_ok(core_, frlg->CB2_ReturnToField, frlg->crc_CB2_ReturnToField))
    return -1;
  uint32_t before = (uint32_t)core_->busRead32(core_, frlg->gCB2_AfterEvolution);
  core_->busWrite32(core_, frlg->gCB2_AfterEvolution, frlg->CB2_ReturnToField | 1u);
  if (!FRLG_CALL(BeginEvolutionScene, mon, target, 1, (uint32_t)slot, NULL)) {
    core_->busWrite32(core_, frlg->gCB2_AfterEvolution, before);
    return -1;
  }
  return 1;
}

/* The START menu's save without its text: SaveQuestLogData, IncrementGameStat(GAME_STAT_SAVED_GAME), TrySavingData (NORMAL,
 * or OVERWRITE_DIFFERENT_FILE for a new game's first save). 1 saved, 0 the game said it failed, -1 not now, -2 never returned. */
static int frlg_save_game(struct mCore *core_) {
  if (!frlg_free_field(core_) || !frlgCap)
    return -1;
  if (!frlg_fn_ok(core_, frlg->SaveQuestLogData, frlg->crc_SaveQuestLogData) ||
      !frlg_fn_ok(core_, frlg->IncrementGameStat, frlg->crc_IncrementGameStat) ||
      !frlg_fn_ok(core_, frlg->TrySavingData, frlg->crc_TrySavingData))
    return -1;
  bool different = core_->busRead8(core_, frlg->gDifferentSaveFile) == 1;
  if (!FRLG_CALL(SaveQuestLogData, 0, 0, 0, 0, NULL) || !FRLG_CALL(IncrementGameStat, 0, 0, 0, 0, NULL))
    return -1;
  uint32_t status = 0;
  frlgCap(FRLG_SAVE_STEPS);
  bool saved = FRLG_CALL(TrySavingData, different ? 4u : 0u, 0, 0, 0, &status);
  frlgCap(0);
  if (!saved)
    return -2;
  if (different)
    core_->busWrite8(core_, frlg->gDifferentSaveFile, 0);
  return (status & 0xFF) == 1 ? 1 : 0;
}

static void frlg_set_call(pk_coop_call_fn call) { frlgCall = call; }
static void frlg_set_cap(pk_coop_cap_fn cap) { frlgCap = cap; }

/* The battle side: refused, every call. */
static int frlg_no(struct mCore *c) { (void)c; return 0; }
static const char *frlg_refused(void) { return "Joined battles are Emerald's"; }
static int frlg_link_install(struct mCore *c, pk_coop_call_fn f) { (void)c, (void)f; return 0; }
static int frlg_take(struct mCore *c, uint8_t *p, int n) { (void)c, (void)p, (void)n; return 0; }
static int frlg_give(struct mCore *c, const uint8_t *p, int n) { (void)c, (void)p, (void)n; return 0; }
static void frlg_tick(struct mCore *c) { (void)c; }
static int frlg_bad_blocks(uint8_t *p, int n) { (void)p, (void)n; return 0; }
static void frlg_leave(struct mCore *c, int x) { (void)c, (void)x; }
static int frlg_result(struct mCore *c, uint8_t *p, int n) { (void)c, (void)p, (void)n; return 0; }
static void frlg_void(struct mCore *c) { (void)c; }
static void frlg_reset(struct mCore *c) { (void)c; }
static int frlg_caught(struct mCore *c, uint8_t *p) { (void)c, (void)p; return 0; }
static int frlg_go(struct mCore *c, const struct pk_coop_link_setup *s) { (void)c, (void)s; return 0; }
static void frlg_join_trainers(struct mCore *c, int *t) { (void)c; t[0] = t[1] = 0; }
static int frlg_give_mon(struct mCore *c, const uint8_t *p) { (void)c, (void)p; return -1; }
static int frlg_story_arm(struct mCore *c, pk_coop_call_fn f, uint16_t t) { (void)c, (void)f, (void)t; return 0; }
static int frlg_story_go(struct mCore *c, struct pk_coop_link_setup *s) { (void)c, (void)s; return 0; }
static int frlg_minus(struct mCore *c) { (void)c; return -1; }
