/* Capsule's companion on PC (the same as the iPhone's and Android's): the GBA core's retro_pd_assist JSON, read every
 * half second, shown as the team in small at the window's top left and as a page (C, or the PC menu's ASSISTANT): the
 * team with IVs / EVs / nature / stats / moves, and the wild Pokemon of the place with their odds. Header-only, included
 * by main.c in Capsule's build. */
#ifndef CAPSULE_ASSIST_H
#define CAPSULE_ASSIST_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_canvas.h"
#include "pd_style.h"

/* ---- a small JSON reader: the document as a tree of nodes in a fixed pool ---- */
enum { AJ_NULL, AJ_BOOL, AJ_NUM, AJ_STR, AJ_ARR, AJ_OBJ };
struct aj_node {
  int type;
  double num;
  const char *str; // AJ_STR: the text (unescaped, in ajText); a member's key likewise
  const char *key;
  int child, next; // first child, next sibling (-1 none)
};
#define AJ_NODES 4096
static struct aj_node ajNodes[AJ_NODES];
static int ajCount;
static char ajText[48 * 1024];
static size_t ajTextAt;
static const char *ajAt;

static void aj_space(void) {
  while (*ajAt == ' ' || *ajAt == '\n' || *ajAt == '\r' || *ajAt == '\t')
    ajAt++;
}
static const char *aj_string(void) { // at the opening quote
  if (*ajAt != '"')
    return NULL;
  ajAt++;
  char *out = ajText + ajTextAt;
  size_t n = 0, room = sizeof ajText - ajTextAt - 1;
  while (*ajAt && *ajAt != '"') {
    char ch = *ajAt++;
    if (ch == '\\' && *ajAt) {
      char e = *ajAt++;
      if (e == 'u') { // \uXXXX: as UTF-8
        unsigned cp = 0;
        for (int i = 0; i < 4 && *ajAt; i++, ajAt++) {
          char h = *ajAt;
          cp = cp * 16 + (unsigned)(h >= 'a' ? h - 'a' + 10 : h >= 'A' ? h - 'A' + 10 : h - '0');
        }
        char u[3];
        int k = 0;
        if (cp < 0x80)
          u[k++] = (char)cp;
        else if (cp < 0x800) {
          u[k++] = (char)(0xC0 | cp >> 6);
          u[k++] = (char)(0x80 | (cp & 63));
        } else {
          u[k++] = (char)(0xE0 | cp >> 12);
          u[k++] = (char)(0x80 | ((cp >> 6) & 63));
          u[k++] = (char)(0x80 | (cp & 63));
        }
        for (int i = 0; i < k && n < room; i++)
          out[n++] = u[i];
        continue;
      }
      ch = e == 'n' ? '\n' : e == 't' ? '\t' : e;
    }
    if (n < room)
      out[n++] = ch;
  }
  if (*ajAt == '"')
    ajAt++;
  out[n] = 0;
  ajTextAt += n + 1;
  if (ajTextAt >= sizeof ajText)
    ajTextAt = sizeof ajText - 1;
  return out;
}
static int aj_value(int depth) {
  aj_space();
  if (ajCount >= AJ_NODES || depth > 16 || !*ajAt)
    return -1;
  int me = ajCount++;
  struct aj_node *n = &ajNodes[me];
  memset(n, 0, sizeof *n);
  n->child = n->next = -1;
  if (*ajAt == '{' || *ajAt == '[') {
    bool obj = *ajAt == '{';
    char close = obj ? '}' : ']';
    n->type = obj ? AJ_OBJ : AJ_ARR;
    ajAt++;
    int last = -1;
    for (;;) {
      aj_space();
      if (*ajAt == close) {
        ajAt++;
        break;
      }
      if (!*ajAt)
        return -1;
      const char *key = NULL;
      if (obj) {
        key = aj_string();
        aj_space();
        if (*ajAt != ':')
          return -1;
        ajAt++;
      }
      int v = aj_value(depth + 1);
      if (v < 0)
        return -1;
      ajNodes[v].key = key;
      if (last < 0)
        ajNodes[me].child = v;
      else
        ajNodes[last].next = v;
      last = v;
      aj_space();
      if (*ajAt == ',')
        ajAt++;
    }
  } else if (*ajAt == '"') {
    n->type = AJ_STR;
    n->str = aj_string();
  } else if (!strncmp(ajAt, "true", 4) || !strncmp(ajAt, "false", 5)) {
    n->type = AJ_BOOL;
    n->num = *ajAt == 't';
    ajAt += *ajAt == 't' ? 4 : 5;
  } else if (!strncmp(ajAt, "null", 4)) {
    ajAt += 4;
  } else {
    char *end;
    n->type = AJ_NUM;
    n->num = strtod(ajAt, &end);
    if (end == ajAt)
      return -1;
    ajAt = end;
  }
  return me;
}
static int aj_get(int obj, const char *key) {
  if (obj < 0)
    return -1;
  for (int c = ajNodes[obj].child; c >= 0; c = ajNodes[c].next)
    if (ajNodes[c].key && !strcmp(ajNodes[c].key, key))
      return c;
  return -1;
}
static int aj_int(int obj, const char *key, int def) {
  int n = aj_get(obj, key);
  return n >= 0 && (ajNodes[n].type == AJ_NUM || ajNodes[n].type == AJ_BOOL) ? (int)ajNodes[n].num : def;
}
static void aj_copy(int obj, const char *key, char *out, size_t cap) {
  int n = aj_get(obj, key);
  snprintf(out, cap, "%s", n >= 0 && ajNodes[n].type == AJ_STR && ajNodes[n].str ? ajNodes[n].str : "");
}
static int aj_ints(int obj, const char *key, int *out, int max) {
  int n = aj_get(obj, key), k = 0;
  if (n < 0 || ajNodes[n].type != AJ_ARR)
    return 0;
  for (int c = ajNodes[n].child; c >= 0 && k < max; c = ajNodes[c].next)
    out[k++] = (int)ajNodes[c].num;
  return k;
}

/* ---- the companion's data ---- */
struct assist_mon {
  char name[32], nick[32], status[16], item[40], nature[24], hiddenPower[24];
  int level, hp, maxHp, gender;
  bool shiny, egg, hasIvs, hasEvs, hasStats;
  int ivs[6], evs[6], stats[6], natureUp, natureDown;
  struct {
    char name[32];
    int pp;
  } moves[4];
  int moveCount;
};
struct assist_wild {
  char name[32];
  int minLevel, maxLevel, percent;
  bool caught;
};
struct assist_method {
  int id, count;
  char name[40]; // the core's own name (a DS game's methods: ids 100 and up)
  struct assist_wild mons[16];
};
struct assist_pocket {
  char name[32];
  int count;
  struct {
    char name[32];
    int count;
  } items[48];
};
static struct {
  bool valid;
  char place[48];
  int money, missing; // missing: the place's wild species not caught yet (-1: not said)
  bool inBattle, hasFoe, wildBattle;
  struct assist_pocket pockets[10];
  int pocketCount;
  struct assist_mon team[6], foe;
  int teamCount;
  struct assist_method methods[8];
  int methodCount;
} assist;

static void assist_read_mon(int o, struct assist_mon *m) {
  memset(m, 0, sizeof *m);
  aj_copy(o, "name", m->name, sizeof m->name);
  aj_copy(o, "nickname", m->nick, sizeof m->nick);
  aj_copy(o, "status", m->status, sizeof m->status);
  aj_copy(o, "item", m->item, sizeof m->item);
  aj_copy(o, "nature", m->nature, sizeof m->nature);
  aj_copy(o, "hiddenPower", m->hiddenPower, sizeof m->hiddenPower);
  m->level = aj_int(o, "level", 0);
  m->hp = aj_int(o, "hp", 0);
  m->maxHp = aj_int(o, "maxHp", 0);
  m->gender = aj_int(o, "gender", 0); // pd_gender: 0 none, 1 male, 2 female
  m->shiny = aj_int(o, "shiny", 0);
  m->egg = aj_int(o, "egg", 0);
  m->hasIvs = aj_ints(o, "ivs", m->ivs, 6) == 6;
  m->hasEvs = aj_ints(o, "evs", m->evs, 6) == 6;
  m->hasStats = aj_ints(o, "stats", m->stats, 6) == 6;
  m->natureUp = aj_int(o, "natureUp", -1);
  m->natureDown = aj_int(o, "natureDown", -1);
  int mv = aj_get(o, "moves");
  for (int c = mv >= 0 ? ajNodes[mv].child : -1; c >= 0 && m->moveCount < 4; c = ajNodes[c].next) {
    aj_copy(c, "name", m->moves[m->moveCount].name, sizeof m->moves[0].name);
    m->moves[m->moveCount++].pp = aj_int(c, "pp", 0);
  }
}

/* The core's JSON into `assist`; false (and `assist` left as it was) when there is none. */
static bool assist_parse(const char *json) {
  ajCount = 0;
  ajTextAt = 0;
  ajAt = json;
  int root = aj_value(0);
  if (root < 0 || ajNodes[root].type != AJ_OBJ)
    return false;
  memset(&assist, 0, sizeof assist);
  assist.valid = true;
  aj_copy(root, "place", assist.place, sizeof assist.place);
  assist.money = aj_int(root, "money", 0);
  assist.inBattle = aj_int(root, "inBattle", 0);
  assist.wildBattle = aj_int(root, "wildBattle", 0);
  assist.missing = aj_int(root, "missing", -1);
  int bag = aj_get(root, "bag");
  for (int c = bag >= 0 ? ajNodes[bag].child : -1; c >= 0 && assist.pocketCount < 10; c = ajNodes[c].next) {
    struct assist_pocket *p = &assist.pockets[assist.pocketCount++];
    aj_copy(c, "pocket", p->name, sizeof p->name);
    int items = aj_get(c, "items");
    for (int i = items >= 0 ? ajNodes[items].child : -1; i >= 0 && p->count < 48; i = ajNodes[i].next) {
      aj_copy(i, "name", p->items[p->count].name, sizeof p->items[0].name);
      p->items[p->count++].count = aj_int(i, "count", 0);
    }
  }
  int team = aj_get(root, "team");
  for (int c = team >= 0 ? ajNodes[team].child : -1; c >= 0 && assist.teamCount < 6; c = ajNodes[c].next)
    assist_read_mon(c, &assist.team[assist.teamCount++]);
  int foe = aj_get(root, "foe");
  if (foe >= 0 && ajNodes[foe].type == AJ_OBJ) {
    assist_read_mon(foe, &assist.foe);
    assist.hasFoe = true;
  }
  int wild = aj_get(root, "wild");
  for (int c = wild >= 0 ? ajNodes[wild].child : -1; c >= 0 && assist.methodCount < 8; c = ajNodes[c].next) {
    struct assist_method *m = &assist.methods[assist.methodCount++];
    m->id = aj_int(c, "methodId", -1);
    aj_copy(c, "method", m->name, sizeof m->name);
    int mons = aj_get(c, "mons");
    for (int w = mons >= 0 ? ajNodes[mons].child : -1; w >= 0 && m->count < 16; w = ajNodes[w].next) {
      struct assist_wild *x = &m->mons[m->count++];
      aj_copy(w, "name", x->name, sizeof x->name);
      x->minLevel = aj_int(w, "minLevel", 0);
      x->maxLevel = aj_int(w, "maxLevel", 0);
      x->percent = aj_int(w, "percent", 0);
      x->caught = aj_int(w, "caught", 0);
    }
  }
  return true;
}

/* retro_pd_assist (NULL: this core has none) and a refresh from it; retro_pd_assist_map, the region map with the
 * player, read when the page opens. */
static int (*assistFn)(char *, int);
static int (*assistMapFn)(uint32_t *, int, int *, int *);
static int (*assistReqFn)(int *, int *); /* what the core asks the page to open (retro_pd_assist_request) */
static uint32_t assistMapPx[512 * 512];
static int assistMapW, assistMapH; // 0: no map
static char assistJson[64 * 1024];
static void assist_refresh(void) {
  if (!assistFn)
    return;
  int n = assistFn(assistJson, (int)sizeof assistJson);
  if (n <= 0 || n >= (int)sizeof assistJson) {
    assist.valid = false;
    return;
  }
  if (!assist_parse(assistJson))
    assist.valid = false;
}

static void assist_refresh_map(void) {
  assistMapW = assistMapH = 0;
  int w = 0, h = 0;
  if (assistMapFn && assistMapFn(assistMapPx, 512 * 512, &w, &h) == 1 && w > 0 && h > 0) {
    assistMapW = w;
    assistMapH = h;
  }
}

/* ---- drawing ---- */
static const char *assist_method_name(const struct assist_method *m) {
  int id = m->id;
  if (id >= 100)
    return m->name[0] ? m->name : "AUTRE";
  static const char *const N[8] = {"HERBES / GROTTE", "SURF", "ÉCLATE-ROC", "CANNE", "SUPER CANNE", "MÉGA CANNE",
                                   "COUP D'BOULE", "ARBRES RARES"};
  return id >= 0 && id < 8 ? N[id] : "AUTRE";
}
static uint32_t assist_hp_color(int hp, int max) {
  int f = max > 0 ? hp * 100 / max : 0;
  return f > 50 ? 0x6FD46F : f > 20 ? 0xF2C84B : 0xE5534B;
}
static void assist_bar(struct pd_canvas *c, int x, int y, int w, int h, int v, int max, uint32_t color) {
  pd_fill(c, x, y, w, h, 0x303030);
  int f = max > 0 ? (v > max ? max : v < 0 ? 0 : v) * (w - 2) / max : 0;
  if (f > 0)
    pd_fill(c, x + 1, y + 1, f, h - 2, color);
}
#define ASSIST_MINI(c, x, y, s, col) pd_text_mini(c, x, y, s, col, PD_NO_SHADOW, 2, 3)

/* The team in small, at the top left: name, level and HP bar per member. */
static int assist_iv_total(const struct assist_mon *m) {
  int t = 0;
  for (int i = 0; i < 6; i++)
    t += m->ivs[i];
  return t;
}

static void assist_strip_draw(struct pd_canvas *c) {
  bool foe = assist.valid && assist.inBattle && assist.hasFoe && assist.foe.hasIvs;
  if (!assist.valid || (!assist.teamCount && !foe))
    return;
  const int rowH = 13, w = 74;
  int top = foe ? rowH : 0;
  int h = assist.teamCount * rowH + 4 + top;
  pd_round_rect(c, 2, 2, w, h, 2, 0x1C1C24);
  if (foe) { // the foe out, its IVs added up (a wild one's tell if it's worth catching)
    char line[24];
    pd_round_rect(c, 3, 3, w - 2, rowH - 1, 2, 0x7A2424);
    snprintf(line, sizeof line, "%s IV %d", assist.wildBattle ? "SAUVAGE" : "ADVERSE", assist_iv_total(&assist.foe));
    ASSIST_MINI(c, 5, 3, line, 0xF4EEDC);
  }
  for (int i = 0; i < assist.teamCount; i++) {
    const struct assist_mon *m = &assist.team[i];
    int y = 4 + top + i * rowH;
    char lv[16];
    snprintf(lv, sizeof lv, m->egg ? "" : "N.%d", m->level);
    pd_clip(c, 5, y, w - 30, rowH);
    ASSIST_MINI(c, 5, y - 1, m->egg ? "OEUF" : m->nick[0] ? m->nick : m->name, 0xF4EEDC);
    pd_unclip(c);
    ASSIST_MINI(c, w - 22, y - 1, lv, 0xB8B0A0);
    if (!m->egg)
      assist_bar(c, 5, y + 9, w - 8, 3, m->hp, m->maxHp, assist_hp_color(m->hp, m->maxHp));
  }
}

/* The page: ÉQUIPE (the members, then the foe in a battle) and ZONE. */
static struct {
  int tab, selected, scroll;
} assistView;

static int assist_entries(void) { return assist.teamCount + (assist.inBattle && assist.hasFoe ? 1 : 0); }

/* The page opens: a fresh read and map, on the foe in a battle. */
static void assist_open(void) {
  assist_refresh();
  assist_refresh_map();
  assistView.scroll = 0;
  if (assist.valid && assist.inBattle && assist.hasFoe)
    assistView.selected = assist.teamCount; // the foe's entry, after the team
}

/* Its keys: LEFT / RIGHT the tab, UP / DOWN the member (or a list's scroll). false = close it (B). */
static bool assist_input(bool up, bool down, bool left, bool right, bool back) {
  if (back)
    return false;
  if (left || right) {
    assistView.tab = (assistView.tab + (right ? 1 : 3)) % 4;
    assistView.scroll = 0;
  }
  if (assistView.tab == 0) {
    int n = assist_entries();
    if (n > 0) {
      if (up)
        assistView.selected = (assistView.selected + n - 1) % n;
      if (down)
        assistView.selected = (assistView.selected + 1) % n;
    }
  } else {
    if (up && assistView.scroll > 0)
      assistView.scroll--;
    if (down)
      assistView.scroll++;
  }
  return true;
}

static void assist_mon_detail(struct pd_canvas *c, int x, int y, int w, int h, const struct assist_mon *m) {
  char line[96];
  pd_clip(c, x, y, w, h);
  snprintf(line, sizeof line, "%s%s", m->egg ? "OEUF" : m->nick[0] ? m->nick : m->name,
           m->gender == 1 ? " (M)" : m->gender == 2 ? " (F)" : "");
  pd_text_fit(c, x, y, w - 44, line, PD_VALUE, PD_VALUE_SHADOW);
  snprintf(line, sizeof line, "N.%d", m->level);
  pd_text_right(c, x + w, y, line, PD_VALUE, PD_VALUE_SHADOW);
  y += 15;
  bool named = m->nick[0] && strcmp(m->nick, m->name);
  snprintf(line, sizeof line, "%s%s%sPV %d/%d%s%s", named ? m->name : "", named ? "   " : "",
           m->shiny ? "CHROMATIQUE   " : "", m->hp, m->maxHp, m->status[0] ? "   " : "", m->status);
  ASSIST_MINI(c, x, y, line, PD_LABEL);
  y += 11;
  if (m->nature[0] || m->hiddenPower[0]) {
    snprintf(line, sizeof line, "%s%s%s%s", m->nature[0] ? "Nature " : "", m->nature,
             m->hiddenPower[0] ? (m->nature[0] ? "   Puiss. Cachée " : "Puiss. Cachée ") : "", m->hiddenPower);
    ASSIST_MINI(c, x, y, line, PD_LABEL);
    y += 11;
  }
  if (m->item[0]) {
    snprintf(line, sizeof line, "Objet %s", m->item);
    ASSIST_MINI(c, x, y, line, PD_LABEL);
    y += 11;
  }
  y += 2;
  // The stats as the game's summary orders them: HP, Atk, Def, Sp. Atk, Sp. Def, Speed (the JSON's 0, 1, 2, 4, 5, 3).
  static const int ORDER[6] = {0, 1, 2, 4, 5, 3};
  static const char *const LABELS[6] = {"PV", "ATTAQUE", "DÉFENSE", "ATQ. SPÉ.", "DÉF. SPÉ.", "VITESSE"};
  int cStat = x + 58, cIv = x + 84, cEv = x + w - 58;
  ASSIST_MINI(c, cStat, y, "STAT", PD_MUTED);
  ASSIST_MINI(c, cIv, y, "IV", PD_MUTED);
  ASSIST_MINI(c, cEv, y, "EV", PD_MUTED);
  y += 10;
  for (int r = 0; r < 6; r++) {
    int s = ORDER[r];
    bool upS = m->natureUp == s, downS = m->natureDown == s;
    uint32_t col = upS ? 0xFF8A66 : downS ? 0x63B5F5 : PD_LABEL;
    snprintf(line, sizeof line, "%s%s", LABELS[r], upS ? " +" : downS ? " -" : "");
    ASSIST_MINI(c, x, y, line, col);
    if (m->hasStats) {
      snprintf(line, sizeof line, "%d", m->stats[s]);
      ASSIST_MINI(c, cStat, y, line, PD_VALUE);
    }
    if (m->hasIvs) {
      snprintf(line, sizeof line, "%d", m->ivs[s]);
      ASSIST_MINI(c, cIv, y, line, m->ivs[s] == 31 ? 0x6FD46F : PD_VALUE);
      assist_bar(c, cIv + 14, y + 3, cEv - cIv - 20, 4, m->ivs[s], 31, m->ivs[s] == 31 ? 0x6FD46F : 0xF2C84B);
    } else
      ASSIST_MINI(c, cIv, y, "?", PD_MUTED);
    if (m->hasEvs) {
      snprintf(line, sizeof line, "%d", m->evs[s]);
      ASSIST_MINI(c, cEv, y, line, PD_VALUE);
      assist_bar(c, cEv + 20, y + 3, x + w - cEv - 20, 4, m->evs[s], 252, 0x63B5F5);
    } else
      ASSIST_MINI(c, cEv, y, "?", PD_MUTED);
    y += 10;
  }
  if (m->hasIvs || m->hasEvs) {
    int evs = 0;
    for (int i = 0; i < 6; i++)
      evs += m->evs[i];
    snprintf(line, sizeof line, m->hasEvs ? "IV %d / 186    EV %d / 510" : "IV %d / 186", assist_iv_total(m), evs);
    ASSIST_MINI(c, x, y, line, PD_MUTED);
    y += 10;
  }
  y += 3;
  for (int i = 0; i < m->moveCount; i++) {
    int mx = x + (i % 2) * (w / 2), my = y + (i / 2) * 11;
    snprintf(line, sizeof line, "%s  %d PP", m->moves[i].name, m->moves[i].pp);
    ASSIST_MINI(c, mx, my, line, PD_LABEL);
  }
  pd_unclip(c);
}

static void assist_page_draw(struct pd_canvas *c) {
  const int M = 4, TITLE = 24;
  pd_backdrop(c);
  int w = c->w - 2 * M;
  int f = pd_title_box(c, M, M, w, TITLE, PD_TITLE_FILL);
  pd_text(c, M + f + 6, pd_text_y(M, TITLE), "ASSISTANT", PD_TITLE_TEXT, PD_TITLE_SHADOW);
  // The tabs, at the title's right.
  static const char *const TABS[4] = {"ÉQUIPE", "ZONE", "SAC", "CARTE"};
  int tx = M + w - f - 4;
  for (int t = 3; t >= 0; t--) {
    int tw = pd_text_width(TABS[t]) + 8;
    tx -= tw;
    if (t == assistView.tab)
      pd_round_rect(c, tx, M + 4, tw, TITLE - 8, 2, PD_ROW_SELECTED);
    pd_text(c, tx + 4, pd_text_y(M, TITLE), TABS[t], t == assistView.tab ? PD_VALUE : PD_TITLE_TEXT,
            t == assistView.tab ? PD_VALUE_SHADOW : PD_TITLE_SHADOW);
    tx -= 2;
  }
  int ly = M + TITLE + 4, lh = c->h - ly - M - 12;
  pd_list_box(c, M, ly, w, lh);
  int x = M + 7, y = ly + 7, iw = w - 14, ih = lh - 14;
  // pd_text_mini takes a short string: the hints a piece at a time.
  static const char *const HINTS[3] = {"GAUCHE DROITE : ONGLET", "HAUT BAS : CHOISIR", "B : FERMER"};
  for (int i = 0, hx = M + 2; i < 3; i++)
    hx += pd_text_mini(c, hx, c->h - M - 10, HINTS[i], PD_ON_BACKDROP, PD_NO_SHADOW, 2, 3) + 14;
  if (!assist.valid) {
    pd_text(c, x + 4, y + 4, "Rien à afficher pour ce jeu.", PD_LABEL, PD_LABEL_SHADOW);
    return;
  }
  char line[96];
  if (assistView.tab == 0) {
    int n = assist_entries();
    if (!n) {
      pd_text(c, x + 4, y + 4, "Pas encore de Pokémon.", PD_LABEL, PD_LABEL_SHADOW);
      return;
    }
    if (assistView.selected >= n)
      assistView.selected = n - 1;
    const int listW = 92, rowH = ih / 7 > 26 ? 26 : ih / 7;
    for (int i = 0; i < n; i++) {
      bool foe = i >= assist.teamCount;
      const struct assist_mon *m = foe ? &assist.foe : &assist.team[i];
      int ry = y + i * rowH + (foe ? 4 : 0);
      if (i == assistView.selected)
        pd_fill(c, x, ry, listW, rowH, PD_ROW_SELECTED);
      pd_clip(c, x + 3, ry, listW - 6, rowH);
      pd_text(c, x + 3, ry, m->egg ? "OEUF" : m->nick[0] ? m->nick : m->name,
              i == assistView.selected ? PD_VALUE : PD_LABEL, PD_NO_SHADOW);
      pd_unclip(c);
      snprintf(line, sizeof line, foe ? (assist.wildBattle ? "SAUVAGE  N.%d" : "ADVERSE  N.%d") : "N.%d", m->level);
      ASSIST_MINI(c, x + 3, ry + 13, line, PD_MUTED);
      if (!m->egg)
        assist_bar(c, x + listW - 34, ry + 16, 30, 4, m->hp, m->maxHp, assist_hp_color(m->hp, m->maxHp));
    }
    pd_fill(c, x + listW + 4, y, 1, ih, PD_DIVIDER);
    int sel = assistView.selected;
    assist_mon_detail(c, x + listW + 10, y, iw - listW - 12, ih,
                      sel >= assist.teamCount ? &assist.foe : &assist.team[sel]);
    return;
  }
  if (assistView.tab == 3) { // CARTE: the region map with the player's head, as large as fits
    if (!assistMapW) {
      pd_text(c, x + 4, y + 4, "Pas de carte pour ce jeu.", PD_LABEL, PD_LABEL_SHADOW);
      return;
    }
    int sw = iw * 256 / assistMapW, sh = ih * 256 / assistMapH, sc = sw < sh ? sw : sh; // 8.8 fixed point
    if (sc >= 512)
      sc = sc / 256 * 256; // whole scales when it grows: crisp pixels
    int dw = assistMapW * sc / 256, dh = assistMapH * sc / 256;
    int ox = x + (iw - dw) / 2, oy = y + (ih - dh) / 2;
    for (int yy = 0; yy < dh; yy++) {
      if (oy + yy < 0 || oy + yy >= c->h)
        continue;
      const uint32_t *row = assistMapPx + (yy * 256 / sc) * assistMapW;
      for (int xx = 0; xx < dw; xx++)
        if (ox + xx >= 0 && ox + xx < c->w)
          c->px[(oy + yy) * c->w + ox + xx] = row[xx * 256 / sc] & 0xFFFFFF;
    }
    return;
  }
  if (assistView.tab == 2) { // SAC: pocket by pocket
    pd_clip(c, x, y, iw, ih);
    int lineH = 13, rows = ih / lineH, total = 0;
    for (int p = 0; p < assist.pocketCount; p++)
      total += assist.pockets[p].count ? 1 + assist.pockets[p].count : 0;
    if (!total)
      pd_text(c, x + 2, y + 2, "Le sac est vide.", PD_LABEL, PD_LABEL_SHADOW);
    if (assistView.scroll > (total > rows ? total - rows : 0))
      assistView.scroll = total > rows ? total - rows : 0;
    int row = 0;
    for (int p = 0; p < assist.pocketCount; p++) {
      const struct assist_pocket *pk = &assist.pockets[p];
      if (!pk->count)
        continue;
      for (int i = -1; i < pk->count; i++, row++) {
        int r = row - assistView.scroll;
        if (r < 0 || r >= rows)
          continue;
        int ry = y + r * lineH;
        if (i < 0) {
          ASSIST_MINI(c, x + 2, ry + 2, pk->name, 0xE8B04A);
          continue;
        }
        ASSIST_MINI(c, x + 10, ry + 1, pk->items[i].name, PD_LABEL);
        snprintf(line, sizeof line, "x %d", pk->items[i].count);
        ASSIST_MINI(c, x + iw - 40, ry + 1, line, PD_VALUE);
      }
    }
    if (total > rows) {
      int track = rows * lineH, th = track * rows / total, ty = track * assistView.scroll / total;
      pd_fill(c, x + iw - 3, y + ty, 2, th < 6 ? 6 : th, PD_MUTED);
    }
    pd_unclip(c);
    return;
  }
  // ZONE: the place, then each way to meet wild Pokemon and its odds.
  pd_clip(c, x, y, iw, ih);
  snprintf(line, sizeof line, "%s", assist.place[0] ? assist.place : "Ici");
  pd_text_fit(c, x + 2, y, iw - 4, line, PD_VALUE, PD_VALUE_SHADOW);
  if (assist.missing >= 0 && assist.methodCount) {
    if (assist.missing)
      snprintf(line, sizeof line, assist.missing == 1 ? "1 À ATTRAPER" : "%d À ATTRAPER", assist.missing);
    else
      snprintf(line, sizeof line, "TOUT ATTRAPÉ");
    int lw = pd_text_mini(c, -1000, 0, line, 0, PD_NO_SHADOW, 2, 3);
    pd_text_mini(c, x + iw - lw - 4, y + 3, line, assist.missing ? 0xE8B04A : 0x6FD46F, PD_NO_SHADOW, 2, 3);
  }
  int lineH = 13, rows = (ih - 18) / lineH, total = 0;
  for (int k = 0; k < assist.methodCount; k++)
    total += 1 + assist.methods[k].count;
  if (assistView.scroll > (total > rows ? total - rows : 0))
    assistView.scroll = total > rows ? total - rows : 0;
  if (!assist.methodCount)
    pd_text(c, x + 2, y + 20, "Pas de Pokémon sauvage ici.", PD_LABEL, PD_LABEL_SHADOW);
  int row = 0, by = y + 18;
  for (int k = 0; k < assist.methodCount; k++) {
    const struct assist_method *m = &assist.methods[k];
    for (int i = -1; i < m->count; i++, row++) {
      int r = row - assistView.scroll;
      if (r < 0 || r >= rows)
        continue;
      int ry = by + r * lineH;
      if (i < 0) {
        ASSIST_MINI(c, x + 2, ry + 2, assist_method_name(m), 0xE8B04A);
        continue;
      }
      const struct assist_wild *wm = &m->mons[i];
      ASSIST_MINI(c, x + 10, ry + 1, wm->name, PD_LABEL);
      if (wm->caught)
        pd_round_rect(c, x + 4, ry + 5, 4, 4, 1, 0xE5534B);
      if (wm->minLevel == wm->maxLevel)
        snprintf(line, sizeof line, "N.%d", wm->minLevel);
      else
        snprintf(line, sizeof line, "N.%d-%d", wm->minLevel, wm->maxLevel);
      ASSIST_MINI(c, x + iw / 2, ry + 1, line, PD_MUTED);
      snprintf(line, sizeof line, "%d %%", wm->percent);
      assist_bar(c, x + iw - 90, ry + 5, 50, 4, wm->percent, 100, 0x6FD46F);
      pd_text_mini(c, x + iw - 34, ry + 1, line, PD_VALUE, PD_NO_SHADOW, 2, 3);
    }
  }
  if (total > rows) {
    int track = rows * lineH, th = track * rows / total, ty = track * assistView.scroll / total;
    pd_fill(c, x + iw - 3, by + ty, 2, th < 6 ? 6 : th, PD_MUTED);
  }
  pd_unclip(c);
}

#endif
