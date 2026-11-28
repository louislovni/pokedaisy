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
    ab_raw(&b, ",\"foe\":");
    assist_mon(&b, &snap.foes[snap.foeActive]);
  }
  // The place's wild Pokemon, by way of meeting them, highest odds first (pd_wild_here: merged per species).
  struct pd_wild_set w;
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
        ab_fmt(&b, ",\"minLevel\":%d,\"maxLevel\":%d,\"percent\":%d,\"caught\":%s}", x->minLv, x->maxLv, x->pct,
               pd_dex_caught(&snap, national) ? "true" : "false");
      }
      ab_raw(&b, "]}");
    }
  }
  ab_raw(&b, "]}");
  if (b.len < cap)
    out[b.len] = 0;
  else if (cap > 0)
    out[cap - 1] = 0;
  return b.len < cap ? b.len : b.len + 1;
}
