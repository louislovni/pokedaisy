/* Capsule's own companion (the assistant): what the running game holds, read here once for every frontend (iPhone,
 * Android, PC) - the team with its IVs, EVs, nature and stats, where the player stands, and the wild Pokemon of that
 * place with their odds - as one JSON text the frontend draws in its own way. Included by pd_libretro.c (its game,
 * snapshot and core). Licensed under the GNU GPL v3 (see LICENSE). */

struct assist_buf {
  char *p;
  int cap, len;
};

static void ab_put(struct assist_buf *b, const char *s, int n) {
  if (b->len + n < b->cap)
    memcpy(b->p + b->len, s, (size_t)n);
  b->len += n;
}

static void ab_raw(struct assist_buf *b, const char *s) { ab_put(b, s, (int)strlen(s)); }

static void ab_fmt(struct assist_buf *b, const char *fmt, ...) {
  char tmp[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  if (n > 0)
    ab_put(b, tmp, n < (int)sizeof tmp ? n : (int)sizeof tmp - 1);
}

/* A JSON string (UTF-8 in, control characters escaped). */
static void ab_str(struct assist_buf *b, const char *s) {
  ab_raw(b, "\"");
  for (; s && *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      char e[2] = {'\\', (char)c};
      ab_put(b, e, 2);
    } else if (c < 0x20) {
      ab_fmt(b, "\\u%04x", c);
    } else {
      ab_put(b, (const char *)&c, 1);
    }
  }
  ab_raw(b, "\"");
}

static void ab_ints(struct assist_buf *b, const char *key, const int *v, int n) {
  ab_fmt(b, ",\"%s\":[", key);
  for (int i = 0; i < n; i++)
    ab_fmt(b, "%s%d", i ? "," : "", v[i]);
  ab_raw(b, "]");
}

/* A type's name in the player's language (Hidden Power's): the companion's tables say "SOMBRE" where the games say
 * "TÉNÈBRES", so the French is this list's. */
static const char *assist_type(const char *en) {
  static const char *const EN[18] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
                                     "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};
  static const char *const FR[18] = {"Normal", "Combat", "Vol", "Poison", "Sol", "Roche", "Insecte", "Spectre", "Acier",
                                     "Feu", "Eau", "Plante", "Électrik", "Psy", "Glace", "Dragon", "Ténèbres", "Fée"};
  const char *lang = pd_tr_language();
  if (!en || !lang || strcmp(lang, "fr"))
    return en ? en : "";
  for (int i = 0; i < 18; i++)
    if (!strcasecmp(en, EN[i]))
      return FR[i];
  return en;
}

static const char *assist_nature(int nature) {
  static const char *const FR[25] = {"Hardi", "Solo", "Brave", "Rigide", "Mauvais", "Assuré", "Docile", "Relax",
                                     "Malin", "Lâche", "Timide", "Pressé", "Sérieux", "Jovial", "Naïf", "Modeste",
                                     "Doux", "Discret", "Pudique", "Foufou", "Calme", "Gentil", "Malpoli", "Prudent",
                                     "Bizarre"};
  const char *lang = pd_tr_language();
  if (nature < 0 || nature >= pd_nature_names_count)
    return "";
  return lang && !strcmp(lang, "fr") && nature < 25 ? FR[nature] : pd_nature_names[nature];
}

static void assist_mon(struct assist_buf *b, const struct pd_mon *m) {
  char name[64], move[64];
  int national = m->egg ? 0 : pd_dex_national(&game, m->species);
  ab_fmt(b, "{\"species\":%d,\"national\":%d,\"name\":", m->species, national);
  ab_str(b, m->egg ? "" : pd_species_name(&game, m->species, name, sizeof name));
  ab_raw(b, ",\"nickname\":");
  ab_str(b, m->nickname);
  ab_fmt(b, ",\"level\":%d,\"hp\":%d,\"maxHp\":%d,\"status\":", m->level, m->hp, m->maxHp);
  ab_str(b, m->status ? pd_status_label(m->status) : "");
  ab_fmt(b, ",\"shiny\":%s,\"egg\":%s,\"gender\":%d", m->shiny ? "true" : "false", m->egg ? "true" : "false", (int)m->gender);
  if (m->hasHeldItem && m->heldItem > 0) {
    ab_raw(b, ",\"item\":");
    ab_str(b, pd_item_name(&game, m->heldItem));
  }
  ab_raw(b, ",\"moves\":[");
  int n = 0;
  for (int i = 0; i < PD_NUM_MOVES; i++) {
    if (m->moves[i] <= 0)
      continue;
    ab_raw(b, n++ ? ",{\"name\":" : "{\"name\":");
    ab_str(b, pd_move_name(&game, m->moves[i], move, sizeof move));
    ab_fmt(b, ",\"pp\":%d}", m->pp[i]);
  }
  ab_raw(b, "]");
  const struct pd_mon_stats *st = &m->stats;
  if (st->valid) {
    int v[6];
    if (st->hasIvs) {
      for (int i = 0; i < 6; i++)
        v[i] = st->ivs[i];
      ab_ints(b, "ivs", v, 6);
    }
    if (st->hasEvs) {
      for (int i = 0; i < 6; i++)
        v[i] = st->evs[i];
      ab_ints(b, "evs", v, 6);
    }
    ab_ints(b, "stats", st->values, 6);
    if (st->hasNature) {
      ab_raw(b, ",\"nature\":");
      ab_str(b, assist_nature(st->nature));
      ab_fmt(b, ",\"natureUp\":%d,\"natureDown\":%d", pd_nature_raises(st->nature), pd_nature_lowers(st->nature));
    }
    if (st->hasHiddenPower && st->hiddenPowerPower > 0) {
      ab_raw(b, ",\"hiddenPower\":");
      ab_str(b, assist_type(pd_type_name(&game, st->hiddenPowerType)));
    }
  }
  ab_raw(b, "}");
}

static const char *assist_pocket(int pocket) {
  static const char *const FR[PD_POCKET_COUNT] = {"Objets", "Poké Balls", "CT & CS", "Baies", "Objets rares", "Soins",
                                                  "Lettres", "Objets de combat", "Méga-Gemmes"};
  static const char *const EN[PD_POCKET_COUNT] = {"Items", "Poké Balls", "TMs & HMs", "Berries", "Key items", "Medicine",
                                                  "Mail", "Battle items", "Mega Stones"};
  const char *lang = pd_tr_language();
  if (pocket < 0 || pocket >= PD_POCKET_COUNT)
    return "";
  return lang && !strcmp(lang, "fr") ? FR[pocket] : EN[pocket];
}

/* The assistant's JSON into out (cap bytes, terminated): its length, or the size it needs when cap is too small, or
 * -1 when no game is read (a Game Boy game's party isn't, yet). Stats in the order HP, Attack, Defense, Speed,
 * Sp. Atk, Sp. Def. Call it between two frames (it reads the game's memory). */
RETRO_API int retro_pd_assist(char *out, int cap) {
  if (!core || !game.cfg)
    return -1;
  snapshot();
  if (!snap.valid)
    return -1;
  struct assist_buf b = {out, cap, 0};
  ab_raw(&b, "{\"game\":");
  ab_str(&b, game.title ? game.title : "");
  ab_raw(&b, ",\"place\":");
  const char *place = snap.mapsec >= 0 ? pd_mapsec_name(&game, snap.mapsec) : NULL;
  ab_str(&b, place ? place : "");
  ab_fmt(&b, ",\"money\":%ld,\"inBattle\":%s,\"team\":[", snap.money, snap.inBattle ? "true" : "false");
  for (int i = 0; i < snap.partyCount && i < PD_PARTY_SIZE; i++) {
    if (i)
      ab_raw(&b, ",");
    assist_mon(&b, &snap.party[i]);
  }
  ab_raw(&b, "]");
  // In a battle: the foe out (a wild one's IVs too, where the game's layout reads them).
  if (snap.inBattle && snap.foeActive >= 0 && snap.foeActive < snap.foeCount) {
    ab_fmt(&b, ",\"wildBattle\":%s,\"foe\":", snap.isTrainer ? "false" : "true");
    assist_mon(&b, &snap.foes[snap.foeActive]);
  }
  // The bag, pocket by pocket (the game's own item names).
  ab_raw(&b, ",\"bag\":[");
  if (snap.bagOk) {
    int pockets = 0;
    for (int p = 0; p < PD_POCKET_COUNT; p++) {
      if (snap.bag[p].count <= 0)
        continue;
      ab_raw(&b, pockets++ ? ",{\"pocket\":" : "{\"pocket\":");
      ab_str(&b, assist_pocket(p));
      ab_raw(&b, ",\"items\":[");
      int n = 0;
      for (int i = 0; i < snap.bag[p].count && i < PD_POCKET_SLOTS; i++) {
        const struct pd_item *it = &snap.bag[p].items[i];
        if (!it->id)
          continue;
        const char *name = pd_item_name(&game, it->id);
        ab_raw(&b, n++ ? ",{\"name\":" : "{\"name\":");
        ab_str(&b, name && *name ? name : "?");
        ab_fmt(&b, ",\"count\":%d}", it->quantity);
      }
      ab_raw(&b, "]}");
    }
  }
  ab_raw(&b, "]");
  // The place's wild Pokemon, by way of meeting them, highest odds first (pd_wild_here: merged per species).
  struct pd_wild_set w;
  int missing[64], missingCount = 0;
  ab_raw(&b, ",\"wild\":[");
  if ((game.cfg->gb || game.cfg->wildHeaders) && pd_wild_here(&game, &snap, &w)) {
    int methods = 0;
    char name[64];
    for (int m = 0; m < PD_WILD_METHODS; m++) {
      if (w.count[m] <= 0)
        continue;
      ab_fmt(&b, "%s{\"methodId\":%d,\"method\":", methods++ ? "," : "", m);
      ab_str(&b, pd_tr(pd_wild_method_name(m)));
      ab_raw(&b, ",\"mons\":[");
      for (int i = 0; i < w.count[m]; i++) {
        const struct pd_wild *x = &w.mons[m][i];
        int national = pd_dex_national(&game, x->species);
        ab_fmt(&b, "%s{\"species\":%d,\"national\":%d,\"name\":", i ? "," : "", x->species, national);
        ab_str(&b, pd_species_name(&game, x->species, name, sizeof name));
        bool caught = pd_dex_caught(&snap, national);
        ab_fmt(&b, ",\"minLevel\":%d,\"maxLevel\":%d,\"percent\":%d,\"caught\":%s}", x->minLv, x->maxLv, x->pct,
               caught ? "true" : "false");
        bool seen = false;
        for (int k = 0; k < missingCount; k++)
          seen |= missing[k] == national;
        if (!caught && !seen && missingCount < 64)
          missing[missingCount++] = national;
      }
      ab_raw(&b, "]}");
    }
  }
  ab_fmt(&b, "],\"missing\":%d}", missingCount);
  if (b.len < cap)
    out[b.len] = 0;
  else if (cap > 0)
    out[cap - 1] = 0;
  return b.len < cap ? b.len : b.len + 1;
}

/* The assistant's MAP: the region map page the player is on, with their head, as 0xAARRGGBB pixels (the page's own
 * frame left out). 1 = drawn into out (*w x *h), -1 = out too small (*w, *h say what it needs), 0 = no map. The first
 * call scans the ROM for the art (well under a second). */
RETRO_API int retro_pd_assist_map(uint32_t *out, int cap, int *w, int *h) {
  if (!core || !game.cfg || !w || !h)
    return 0;
  snapshot();
  if (!snap.valid)
    return 0;
  const struct pd_map_art *art = pd_map_art(&game);
  if (!art || !art->ok || art->pages <= 0)
    return 0;
  int page = 0, tx = -1, ty = -1;
  bool here = pd_map_player_tile(&game, &snap, &page, &tx, &ty);
  if (page < 0 || page >= art->pages)
    page = 0;
  int l = art->crop[page][0], t = art->crop[page][1], r = art->crop[page][2], bt = art->crop[page][3];
  if (r <= l || bt <= t) {
    l = t = 0;
    r = art->w;
    bt = art->h;
  }
  int W = r - l, H = bt - t;
  *w = W;
  *h = H;
  if (!out || cap < W * H)
    return -1;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      out[y * W + x] = 0xFF000000u | (art->page[page][(t + y) * art->w + l + x] & 0xFFFFFF);
  int gender = snap.gender == 1 ? 1 : 0;
  if (here && art->hasHead[gender]) {
    // The head's 16 x 16 centred on its 8 x 8 tile, as the game draws it.
    int hx = tx * 8 + 4 - 8 - l, hy = ty * 8 + 4 - 8 - t;
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        uint32_t p = art->head[gender][y * 16 + x];
        int px = hx + x, py = hy + y;
        if (p != PD_MAP_CLEAR && px >= 0 && py >= 0 && px < W && py < H)
          out[py * W + px] = 0xFF000000u | (p & 0xFFFFFF);
      }
  }
  return 1;
}
