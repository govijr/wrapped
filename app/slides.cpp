// The Wrapped: one slide at a time, drawn with real pixels, and the evidence inspector.
#include <cmath>
#include <ctime>
#include <functional>

#include "app.hpp"

namespace mw {
using namespace axtui;

namespace {

// ---------- JSON helpers ----------
const J* at(const J* o, std::initializer_list<const char*> path) {
  for (const char* k : path) {
    if (!o || o->kind != J::Kind::Object) return nullptr;
    o = o->get(k);
  }
  return o;
}
double num(const J* o, std::initializer_list<const char*> path, double fallback = 0) {
  const J* v = at(o, path);
  return v && v->kind == J::Kind::Number ? v->n : fallback;
}
std::string str(const J* o, std::initializer_list<const char*> path) {
  const J* v = at(o, path);
  return v && v->kind == J::Kind::String ? v->s : "";
}
std::vector<float> floats(const J* a) {
  std::vector<float> v;
  if (a && a->kind == J::Kind::Array) for (const J& x : a->items) v.push_back(static_cast<float>(x.n));
  return v;
}
// [[name, count], ...]
std::vector<std::pair<std::string, double>> pairs(const J* a) {
  std::vector<std::pair<std::string, double>> v;
  if (a && a->kind == J::Kind::Array)
    for (const J& x : a->items)
      if (x.kind == J::Kind::Array && x.items.size() >= 2) v.push_back({x.items[0].s, x.items[1].n});
  return v;
}

float ease(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - std::pow(1 - t, 3.f); }
float clamp01(float t) { return std::clamp(t, 0.f, 1.f); }

// ---------- slides ----------
enum class Kind { Intro, Days, Commits, Agents, Clock, Projects, Languages, Shell, Evidence, Outro };
struct Slide { Kind kind; int field = -1; bool local = true; };

std::vector<Slide> build(const Report& r) {
  const J* s = &r.stats;
  std::vector<Slide> v{{Kind::Intro}};
  if (num(s, {"activity", "activeDays"}) > 0) v.push_back({Kind::Days});
  if (num(s, {"git", "total"}) > 0) v.push_back({Kind::Commits});
  if (num(s, {"agents", "prompts"}) > 0) v.push_back({Kind::Agents});
  if (num(s, {"activity", "total"}) > 0) v.push_back({Kind::Clock});
  if (const J* p = at(s, {"projects"}); p && p->items.size() >= 2) v.push_back({Kind::Projects});
  if (const J* l = at(s, {"git", "langs"}); l && l->items.size() >= 2) v.push_back({Kind::Languages});
  if (num(s, {"shell", "count"}) > 0) v.push_back({Kind::Shell});
  for (size_t i = 0; i < r.fields.size(); ++i)
    if (!r.fields[i].items.empty() || r.fields[i].status == "unclear" || i < 2) v.push_back({Kind::Evidence, static_cast<int>(i), false});
  v.push_back({Kind::Outro});
  return v;
}

struct Ctx {
  Canvas& c;
  Font& mono;
  Rect r;
  float t;  // seconds since this slide appeared
  const Report& rep;
  App& app;
  Palette pal;
  float H, W, cx;
  float y(float k) const { return r.y + r.h * k; }
  float x(float k) const { return r.x + r.w * k; }
};

// Text that rises into place.
void rise(Ctx& k, const std::string& s, float x, float base, float px, W w, Color col, int align, float delay = 0) {
  const float e = ease((k.t - delay) / 0.55f);
  if (e <= 0) return;
  if (align == 1 && x == k.cx) px = fit(s, px, w, k.W * 0.82f);
  draw(k.c, s, x, base + (1 - e) * px * 0.35f, px, w, col.alpha(e), align);
}

// Display headline.
void hero(Ctx& k, const std::string& s, float base, float px, Color col, float delay = 0, float max_w = -1) {
  if (max_w < 0) max_w = k.W * 0.76f;
  px = fit(s, px, W::Black, max_w);
  const float e = ease((k.t - delay) / 0.6f);
  if (e <= 0) return;
  const float yb = base + (1 - e) * px * 0.25f;
  draw(k.c, s, k.cx, yb, px, W::Black, col.alpha(e), 1);
}

void kicker(Ctx& k, const std::string& s, float yk) { rise(k, s, k.cx, k.y(yk), k.H * 0.036f, W::Semibold, kText, 1); }

void chip(Canvas& c, const std::string& s, float x, float base, float px, Color fill, Color ink, int align = 0) {
  const float w = measure(s, px, W::Bold) + px * 1.2f;
  if (align == 1) x -= w / 2;
  if (align == 2) x -= w;
  c.rect({x, base - px * 1.05f, w, px * 1.5f}, fill, px * 0.75f);
  draw(c, s, x + px * 0.6f, base, px, W::Bold, ink);
}

// A row of big numbers with small labels under them.
void stat_row(Ctx& k, const std::vector<std::pair<std::string, std::string>>& items, float base, float delay) {
  if (items.empty()) return;
  const float colw = std::min(k.W * 0.26f, k.W * 0.78f / items.size());
  const float x0 = k.cx - colw * items.size() / 2;
  for (size_t i = 0; i < items.size(); ++i) {
    const float x = x0 + colw * (i + 0.5f);
    const float d = delay + 0.12f * i;
    rise(k, items[i].first, x, base, fit(items[i].first, k.H * 0.07f, W::Heavy, colw * 0.92f), W::Heavy, k.pal.hot, 1, d);
    rise(k, items[i].second, x, base + k.H * 0.04f, fit(items[i].second,k.H * 0.022f,W::Medium,colw*0.94f), W::Medium, kDim, 1, d + 0.05f);
  }
}

// Horizontal bars: label, value.
void bars(Ctx& k, const std::vector<std::tuple<std::string, double, std::string>>& rows, float top, float width, float row_h, float delay) {
  if (rows.empty()) return;
  double max = 1;
  for (auto& [n, v, tag] : rows) max = std::max(max, v);
  const float lw = width * 0.26f, bw = width - lw - k.H * 0.16f;
  const float x0 = k.cx - width / 2;
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto& [name, v, tag] = rows[i];
    const float e = ease((k.t - delay - 0.08f * i) / 0.8f);
    const float y = top + row_h * i;
    const float px = row_h * 0.42f;
    draw(k.c, name, x0 + lw - k.H * 0.015f, y + row_h * 0.62f, fit(name, px, W::Semibold, lw - k.H * 0.02f), W::Semibold, i == 0 ? kText : mix(kText, kDim, 0.4f), 2);
    const float w = std::max(row_h * 0.5f, static_cast<float>(v / max) * bw * e);
    const float bh = row_h * 0.56f;
    k.c.gradient({x0 + lw, y + (row_h - bh) / 2, w, bh}, mix(k.pal.hot, k.pal.a, 0.15f * i), mix(k.pal.hot, k.pal.b, 0.5f + 0.1f * i), bh / 2);
    if (e > 0.05f) {
      const std::string val = fmt_int(v * e);
      float tx = x0 + lw + w + k.H * 0.012f;
      tx += draw(k.c, val, tx, y + row_h * 0.62f, px, W::Bold, kText);
      if (!tag.empty()) chip(k.c, tag, tx + k.H * 0.012f, y + row_h * 0.6f, px * 0.62f, k.pal.hot, kBg);
    }
  }
}

// ---------- individual slides ----------

void s_intro(Ctx& k) {
  const J* s = &k.rep.stats;
  const float e = ease(k.t / 0.75f);
  const float size = std::min(k.W * 0.28f, k.H * 0.41f);
  ornament(k.c, k.x(0.195f), k.y(0.30f + 0.022f*std::sin(k.t*1.6f)), size*e, true);
  ornament(k.c, k.x(0.83f), k.y(0.68f + 0.026f*std::cos(k.t*1.4f)), size*0.85f*e, false);
  hero(k, std::to_string(k.rep.year), k.y(0.49f), k.H * 0.26f, kLime, 0.08f, k.W*0.39f);
  hero(k, "Mac Wrapped", k.y(0.62f), k.H * 0.125f, kLime, 0.2f, k.W*0.49f);
  std::string summary;
  auto add = [&](double count, const std::string& label) {
    if (count) summary += (summary.empty() ? "" : "   ·   ") + fmt_int(count) + label;
  };
  add(num(s, {"git", "active"}), " repos");
  add(num(s, {"agents", "sessions"}), " agent sessions");
  add(num(s, {"shell", "count"}), " commands");
  add(num(s, {"notes", "total"}), " notes");
  rise(k, summary, k.cx, k.y(0.73f), fit(summary,k.H*0.024f,W::Medium,k.W*0.5f), W::Medium, kDim, 1, 0.5f);
}

void s_days(Ctx& k) {
  const J* s = &k.rep.stats;
  const J* act = at(s, {"activity"});
  kicker(k, "You showed up on", 0.17f);
  const double days = num(act, {"activeDays"});
  const std::string n = fmt_int(days * ease(k.t / 0.9f));
  const float px = k.H * 0.2f;
  const float nw = measure(n, px, W::Black), dw = measure(" days", px * 0.42f, W::Heavy);
  const float x0 = k.cx - (nw + dw) / 2;
  draw(k.c, n, x0, k.y(0.37f), px, W::Black, k.pal.hot);
  draw(k.c, " days", x0 + nw, k.y(0.37f), px * 0.42f, W::Heavy, kText);

  // calendar heatmap: weeks across, weekdays down
  const J* byDay = at(act, {"byDay"});
  const int year = k.rep.year;
  std::tm jan1{}; jan1.tm_year = year - 1900; jan1.tm_mday = 1; jan1.tm_hour = 12;
  std::time_t t0 = std::mktime(&jan1);
  const int first_wd = std::localtime(&t0)->tm_wday;
  const float cell = std::min(k.W * 0.84f / 53, k.H * 0.3f / 7);
  const float gx = k.cx - cell * 53 / 2, gy = k.y(0.45f);
  double max = 1;
  if (byDay) for (auto& [key, v] : byDay->fields) max = std::max(max, v.n);
  const float reveal = k.t / 1.1f;
  static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int last_month = -1;
  for (int d = 0; d < 366; ++d) {
    std::time_t tt = t0 + static_cast<std::time_t>(d) * 86400;
    std::tm tm = *std::localtime(&tt);
    if (tm.tm_year != year - 1900) break;
    const int idx = d + first_wd, wk = idx / 7, wd = idx % 7;
    char key[16]; std::snprintf(key, sizeof key, "%04d-%02d-%02d", year, tm.tm_mon + 1, tm.tm_mday);
    const J* v = byDay ? byDay->get(key) : nullptr;
    const double n = v ? v->n : 0;
    const float x = gx + wk * cell, y = gy + wd * cell;
    if (tm.tm_mon != last_month && wd == 0) {
      last_month = tm.tm_mon;
      draw(k.c, months[tm.tm_mon], x, gy + cell * 7 + k.H * 0.03f, k.H * 0.018f, W::Medium, kDim);
    }
    const float show = clamp01((reveal - wk / 53.f) * 4);
    if (show <= 0) continue;
    if (n <= 0) { k.c.rect({x + cell * 0.12f, y + cell * 0.12f, cell * 0.76f, cell * 0.76f}, Color{255, 255, 255, 0.06f * show}, cell * 0.2f); continue; }
    const float i = static_cast<float>(std::log1p(n) / std::log1p(max));
    const Color c = mix(k.pal.b, k.pal.hot, i);
    if (i > 0.6f) k.c.dot(x + cell / 2, y + cell / 2, cell * 0.38f, c.alpha(0.5f * show), 0.6f);
    k.c.rect({x + cell * 0.1f, y + cell * 0.1f, cell * 0.8f, cell * 0.8f}, c.alpha((0.45f + 0.55f * i) * show), cell * 0.22f);
  }
  const std::string st = fmt_int(num(act, {"streak", "days"}));
  std::string line = "Longest streak  " + st + " days  ·  " + month_day(str(act, {"streak", "start"})) + " – " + month_day(str(act, {"streak", "end"}));
  if (const J* b = at(act, {"busiestDay"})) line += "   ·   Biggest day  " + month_day(b->str("day")) + "  (" + fmt_int(b->num("count")) + " things)";
  rise(k, line, k.cx, k.y(0.83f), k.H * 0.026f, W::Semibold, kText, 1, 0.8f);
  rise(k, "every timestamped commit, agent prompt and dated note this year", k.cx, k.y(0.87f), k.H * 0.019f, W::Regular, kDim, 1, 0.9f);
}

void s_commits(Ctx& k) {
  const J* g = at(&k.rep.stats, {"git"});
  kicker(k, "In " + std::to_string(k.rep.year) + " you made", 0.15f);
  const double total = num(g, {"total"});
  hero(k, fmt_int(total * ease(k.t / 1.0f)), k.y(0.37f), k.H * 0.22f, k.pal.hot);
  rise(k, "commits across " + fmt_int(num(g, {"active"})) + " projects", k.cx, k.y(0.44f), k.H * 0.034f, W::Semibold, kText, 1, 0.2f);
  std::vector<std::tuple<std::string, double, std::string>> rows;
  if (const J* repos = at(g, {"repos"}))
    for (size_t i = 0; i < repos->items.size() && i < 5; ++i)
      rows.push_back({repos->items[i].str("name"), repos->items[i].num("commits"), repos->items[i].flag("newThisYear") ? "NEW" : ""});
  bars(k, rows, k.y(0.5f), std::min(k.W * 0.7f, k.H * 1.4f), k.H * 0.06f, 0.4f);
  std::vector<std::pair<std::string, std::string>> st;
  if (double a = num(g, {"added"})) st.push_back({"+" + fmt_short(a), "lines added"});
  if (double r = num(g, {"removed"})) st.push_back({"−" + fmt_short(r), "lines removed"});
  if (const J* nr = at(g, {"newRepos"}); nr && !nr->items.empty()) st.push_back({fmt_int(nr->items.size()), "new projects started"});
  if (std::string wd = str(g, {"topWeekday"}); !wd.empty()) st.push_back({wd.substr(0, 3), "favourite day to ship"});
  stat_row(k, st, k.y(0.86f), 0.9f);
}

void s_agents(Ctx& k) {
  const J* a = at(&k.rep.stats, {"agents"});
  kicker(k, "You and your coding agents traded", 0.15f);
  const double prompts = num(a, {"prompts"});
  hero(k, fmt_int(prompts * ease(k.t / 1.0f)), k.y(0.38f), k.H * 0.22f, k.pal.hot);
  rise(k, "prompts, in " + fmt_int(num(a, {"sessions"})) + " sessions", k.cx, k.y(0.45f), k.H * 0.034f, W::Semibold, kText, 1, 0.2f);

  // Ring: share of prompts per tool.
  const J* tools = at(a, {"tools"});
  struct T { std::string name; double prompts; Color c; };
  std::vector<T> ts;
  if (tools) for (auto& [name, v] : tools->fields)
    ts.push_back({name == "claude" ? "Claude Code" : name == "codex" ? "Codex" : name, v.num("prompts"), name == "claude" ? rgb(0xff8a4d) : name == "codex" ? rgb(0x5ef2ff) : k.pal.b});
  const float R = k.H * 0.12f, rx = k.cx - k.W * 0.18f, ry = k.y(0.65f);
  double sum = 0;
  for (auto& t : ts) sum += t.prompts;
  float from = 0;
  const float e = ease((k.t - 0.3f) / 1.0f);
  k.c.ring(rx, ry, R, R * 0.28f, 0, 1, Color{255, 255, 255, 0.07f});
  for (auto& t : ts) {
    const float share = sum ? static_cast<float>(t.prompts / sum) : 0;
    k.c.ring(rx, ry, R, R * 0.28f, from * e, (from + share) * e - 0.004f, t.c);
    from += share;
  }
  draw(k.c, fmt_int(sum), rx, ry + k.H * 0.012f, k.H * 0.04f, W::Heavy, kText, 1);
  // legend
  float ly = ry - R * 0.6f;
  const float lx = k.cx - k.W * 0.04f;
  for (auto& t : ts) {
    k.c.dot(lx, ly - k.H * 0.009f, k.H * 0.009f, t.c, 0.5f);
    rise(k, t.name, lx + k.H * 0.025f, ly, k.H * 0.03f, W::Bold, kText, 0, 0.5f);
    const J* tv = tools->get(t.name == "Claude Code" ? "claude" : t.name == "Codex" ? "codex" : t.name);
    std::string d = fmt_int(t.prompts) + " prompts · " + fmt_int(tv ? tv->num("sessions") : 0) + " sessions";
    if (tv && tv->num("tokens") > 0) d += " · " + fmt_short(tv->num("tokens")) + " tokens";
    rise(k, d, lx + k.H * 0.025f, ly + k.H * 0.034f, fit(d,k.H*0.021f,W::Medium,k.W*0.42f), W::Medium, kDim, 0, 0.55f);
    ly += k.H * 0.095f;
  }
  std::vector<std::pair<std::string, std::string>> st;
  if (double tk = num(a, {"tokens"})) st.push_back({fmt_short(tk), "tokens written for you"});
  if (const J* b = at(a, {"busiestDay"})) st.push_back({month_day(b->str("day")), "busiest day · " + fmt_int(b->num("count")) + " prompts"});
  if (const J* l = at(a, {"longest"})) st.push_back({l->str("project"), "longest session · " + fmt_int(l->num("prompts")) + " prompts"});
  stat_row(k, st, k.y(0.86f), 0.9f);
}

void s_clock(Ctx& k) {
  const J* act = at(&k.rep.stats, {"activity"});
  const std::vector<float> h = floats(at(act, {"byHour"}));
  const int peak = static_cast<int>(num(act, {"peakHour"}));
  kicker(k, "Your coding clock says you're", 0.13f);
  const float R0 = k.H * 0.15f, R1 = k.H * 0.28f, ox = k.cx, oy = k.y(0.50f);
  float max = 1;
  for (float v : h) max = std::max(max, v);
  for (int i = 0; i < 24 && i < static_cast<int>(h.size()); ++i) {
    const float a = (i / 24.f) * 6.2832f - 1.5708f;
    const float e = ease((k.t - i * 0.025f) / 0.7f);
    const float len = (R1 - R0) * (0.06f + 0.94f * h[i] / max) * e;
    const Color c = i == peak ? k.pal.hot : mix(k.pal.b, k.pal.a, h[i] / max);
    k.c.line(ox + std::cos(a) * R0, oy + std::sin(a) * R0, ox + std::cos(a) * (R0 + len), oy + std::sin(a) * (R0 + len), k.H * 0.022f, c);
    if (i == peak) k.c.dot(ox + std::cos(a) * (R0 + len), oy + std::sin(a) * (R0 + len), k.H * 0.014f, k.pal.hot, 0.8f);
    if (i % 6 == 0) {
      const float lr = R1 + k.H * 0.04f;
      draw(k.c, hour_label(i), ox + std::cos(a) * lr, oy + std::sin(a) * lr + k.H * 0.008f, k.H * 0.018f, W::Semibold, kDim, 1);
    }
  }
  const std::string name = str(act, {"persona", "name"});
  const float px = fit(name, k.H * 0.09f, W::Black, R0 * 1.75f);
  rise(k, name, ox, oy + px * 0.35f, px, W::Black, kText, 1, 0.3f);
  std::string line = str(act, {"persona", "line"}) + "  Peak hour: " + hour_label(peak) + ".";
  rise(k, line, k.cx, k.y(0.91f) - k.H * 0.035f, k.H * 0.026f, W::Semibold, kText, 1, 0.8f);
  if (double late = num(act, {"lateNight"}))
    rise(k, fmt_int(late) + " things happened between midnight and 5 AM", k.cx, k.y(0.91f), k.H * 0.02f, W::Regular, kDim, 1, 0.9f);
}

void s_projects(Ctx& k) {
  const J* p = at(&k.rep.stats, {"projects"});
  kicker(k, "Where your year went", 0.14f);
  const J& top = p->items[0];
  hero(k, top.str("name"), k.y(0.36f), k.H * 0.18f, k.pal.hot);
  std::string sub;
  if (top.num("commits")) sub += fmt_int(top.num("commits")) + " commits";
  if (top.num("prompts")) sub += (sub.empty() ? "" : "  ·  ") + fmt_int(top.num("prompts")) + " agent prompts";
  rise(k, sub, k.cx, k.y(0.43f), k.H * 0.03f, W::Semibold, kText, 1, 0.2f);
  const float w = std::min(k.W * 0.62f, k.H * 1.2f), x0 = k.cx - w / 2, rh = k.H * 0.065f;
  for (size_t i = 1; i < p->items.size() && i < 7; ++i) {
    const J& it = p->items[i];
    const float y = k.y(0.5f) + rh * (i - 1);
    const float e = ease((k.t - 0.35f - 0.08f * i) / 0.5f);
    if (e <= 0) continue;
    k.c.rect({x0, y, w, rh * 0.84f}, Color{255, 255, 255, 0.05f * e}, rh * 0.2f);
    draw(k.c, std::to_string(i + 1), x0 + rh * 0.45f, y + rh * 0.56f, rh * 0.36f, W::Black, k.pal.hot.alpha(e), 1);
    draw(k.c, it.str("name"), x0 + rh * 1.0f, y + rh * 0.56f, rh * 0.36f, W::Bold, kText.alpha(e));
    std::string d;
    if (it.num("commits")) d += fmt_int(it.num("commits")) + " commits";
    if (it.num("prompts")) d += (d.empty() ? "" : " · ") + fmt_int(it.num("prompts")) + " prompts";
    draw(k.c, d, x0 + w - rh * 0.4f, y + rh * 0.56f, rh * 0.28f, W::Medium, kDim.alpha(e), 2);
  }
  rise(k, "ranked by commits ×3 + agent prompts, matched by folder name", k.cx, k.y(0.91f), k.H * 0.019f, W::Regular, kDim, 1, 0.9f);
}

void s_languages(Ctx& k) {
  const J* g = at(&k.rep.stats, {"git"});
  auto langs = pairs(at(g, {"langs"}));
  kicker(k, "You wrote the most", 0.15f);
  hero(k, langs[0].first, k.y(0.37f), k.H * 0.2f, k.pal.hot);
  rise(k, "by lines changed in your commits", k.cx, k.y(0.44f), k.H * 0.03f, W::Semibold, kText, 1, 0.2f);
  std::vector<std::tuple<std::string, double, std::string>> rows;
  for (size_t i = 0; i < langs.size() && i < 6; ++i) rows.push_back({langs[i].first, langs[i].second, ""});
  bars(k, rows, k.y(0.51f), std::min(k.W * 0.7f, k.H * 1.4f), k.H * 0.06f, 0.4f);
  rise(k, "generated files, lockfiles and imports over 15,000 lines aren't counted", k.cx, k.y(0.91f), k.H * 0.019f, W::Regular, kDim, 1, 0.9f);
}

void s_shell(Ctx& k) {
  const J* sh = at(&k.rep.stats, {"shell"});
  auto rows_in = pairs(at(sh, {"topSubcommands"}));
  const bool dated = at(sh, {"dated"}) && at(sh, {"dated"})->b;
  kicker(k, dated ? "Your top terminal command" : "Your all-time top terminal command", 0.15f);
  if (rows_in.empty()) return;
  hero(k, rows_in[0].first, k.y(0.37f), k.H * 0.2f, k.pal.hot);
  rise(k, fmt_int(rows_in[0].second) + " times", k.cx, k.y(0.44f), k.H * 0.032f, W::Semibold, kText, 1, 0.2f);
  std::vector<std::tuple<std::string, double, std::string>> rows;
  for (size_t i = 1; i < rows_in.size() && i < 7; ++i) rows.push_back({rows_in[i].first, rows_in[i].second, ""});
  bars(k, rows, k.y(0.51f), std::min(k.W * 0.66f, k.H * 1.3f), k.H * 0.056f, 0.4f);
  const std::string note = dated ? fmt_int(num(sh, {"count"})) + " commands with timestamps in " + std::to_string(k.rep.year)
                                 : "Your history file has no timestamps, so these are UNDATED — not counted as " + std::to_string(k.rep.year);
  rise(k, note, k.cx, k.y(0.91f), k.H * 0.021f, W::Medium, dated ? kDim : rgb(0xffa24d), 1, 0.9f);
}

const char* kFieldTitle[] = {"PROJECTS", "SHIPPED", "NEXT UP", "TOOLBOX", "YOUR TASTE"};
const char* kFieldKicker[] = {"In your own words, the project you talked about most", "In your own words, you built", "Ideas & goals you wrote down",
                              "Your toolbox, as you described it", "Things you said you love (and hate)"};

std::string source_line(const Report& rep, const Evidence& e) {
  if (e.doc < 0 || e.doc >= static_cast<int>(rep.docs.size())) return "no source position returned";
  const Doc& d = rep.docs[e.doc];
  // which line of the document?
  int line = 0, cp = 0;
  for (size_t i = 0; i < d.text.size() && cp < e.start; ++i) {
    if ((static_cast<unsigned char>(d.text[i]) & 0xC0) == 0x80) continue;
    if (d.text[i] == '\n') ++line;
    ++cp;
  }
  std::string s = d.label;
  if (line < static_cast<int>(d.meta.size())) {
    const LineMeta& m = d.meta[line];
    if (!m.repo.empty()) s = m.repo + " · commit " + m.hash;
    if (!m.day.empty()) s += " · " + month_day(m.day);
  }
  return s;
}

// Greedy wrap to `width`, at most `max_lines`, with an ellipsis.
std::vector<std::string> wrap_words(const std::string& s, float px, W w, float width, int max_lines) {
  std::vector<std::string> out;
  std::string line, word;
  auto push_word = [&](const std::string& wd) {
    const std::string test = line.empty() ? wd : line + " " + wd;
    if (measure(test, px, w) <= width || line.empty()) line = test;
    else { out.push_back(line); line = wd; }
  };
  for (char ch : s) {
    if (ch == ' ' || ch == '\n') { if (!word.empty()) push_word(word); word.clear(); }
    else word += ch;
  }
  if (!word.empty()) push_word(word);
  if (!line.empty()) out.push_back(line);
  if (static_cast<int>(out.size()) > max_lines) {
    out.resize(max_lines);
    std::string& last = out.back();
    while (!last.empty() && measure(last + "…", px, w) > width) last.pop_back();
    while (!last.empty() && (static_cast<unsigned char>(last.back()) & 0xC0) == 0x80) last.pop_back();
    last += "…";
  }
  return out;
}

void s_evidence(Ctx& k, const Field& f, int fi, int pick) {
  kicker(k, kFieldKicker[fi], 0.12f);
  if (f.items.empty() && f.status == "unclear") {
    hero(k, "Unclear", k.y(0.5f), k.H * 0.16f, k.pal.hot);
    rise(k, "Landmark saw possible answers for \"" + f.label + "\" but couldn't settle on one.", k.cx, k.y(0.6f), k.H * 0.028f, W::Semibold, kText, 1, 0.3f);
    rise(k, "Only clear answers with a source are shown as cards.", k.cx, k.y(0.65f), k.H * 0.022f, W::Regular, kDim, 1, 0.4f);
    return;
  }
  if (f.items.empty()) {
    hero(k, "Not found", k.y(0.5f), k.H * 0.16f, k.pal.hot);
    rise(k, "Landmark returned no span for \"" + f.label + "\" in the text you sent.", k.cx, k.y(0.6f), k.H * 0.028f, W::Semibold, kText, 1, 0.3f);
    rise(k, "That means no evidence was found, not that there is none.", k.cx, k.y(0.65f), k.H * 0.022f, W::Regular, kDim, 1, 0.4f);
    return;
  }
  const std::string head = fi == 0 ? f.items[0].value : kFieldTitle[fi];
  hero(k, head, k.y(0.3f), k.H * 0.15f, k.pal.hot, 0, k.W * 0.86f);
  std::string sub = fmt_int(f.items.size()) + " found by Landmark in the text you sent";
  if (fi == 0 && f.items[0].mentions > 1) sub = "mentioned " + fmt_int(f.items[0].mentions) + "× · " + sub;
  rise(k, sub, k.cx, k.y(0.36f), k.H * 0.024f, W::Medium, kDim, 1, 0.2f);

  // Cards in two columns.
  const int cols = k.W > k.H * 1.5f ? 2 : 1;
  const float gw = std::min(k.W * 0.9f, k.H * 1.9f), gap = k.H * 0.018f;
  const float cw = (gw - gap * (cols - 1)) / cols, ch = k.H * 0.105f;
  const int rows = std::max(1, static_cast<int>((k.y(0.9f) - k.y(0.4f)) / (ch + gap)));
  const int per = rows * cols;
  const int first = std::max(0, std::min(pick - per / 2, static_cast<int>(f.items.size()) - per)) / cols * cols;
  const float x0 = k.cx - gw / 2, y0 = k.y(0.4f);
  for (int i = first; i < static_cast<int>(f.items.size()) && i < first + per; ++i) {
    const Evidence& e = f.items[i];
    const int slot = i - first;
    const float x = x0 + (slot % cols) * (cw + gap), y = y0 + (slot / cols) * (ch + gap);
    const float a = ease((k.t - 0.25f - 0.05f * slot) / 0.45f);
    if (a <= 0) continue;
    const bool sel = i == pick;
    const Rect box{x, y + (1 - a) * ch * 0.3f, cw, ch};
    k.c.rect(box, sel ? mix(rgb(0x1b1726), k.pal.hot, 0.14f).alpha(0.94f * a) : Color{22, 19, 32, 0.82f * a}, ch * 0.16f);
    if (sel) k.c.border(box, k.pal.hot.alpha(a), ch * 0.16f, std::max(2.f, k.H * 0.003f));
    const float px = k.H * 0.025f;
    auto lines = wrap_words("“" + e.value + "”", px, W::Semibold, cw - ch * 0.5f - (sel && e.doc >= 0 ? ch*1.2f : 0.f), 2);
    float ty = box.y + ch * 0.34f;
    for (auto& l : lines) { draw(k.c, l, box.x + ch * 0.22f, ty, px, W::Semibold, kText.alpha(a)); ty += px * 1.2f; }
    std::string meta = source_line(k.rep, e);
    if (e.mentions > 1) meta += "  ·  ×" + std::to_string(e.mentions);
    const float mp = k.H * 0.017f;
    const std::string conf = e.confidence >= 0 ? "conf " + std::to_string(e.confidence).substr(0, 4) : "";
    const float confw = measure(conf, mp, W::Medium);
    auto ml = wrap_words(meta, mp, W::Medium, cw - ch * 0.5f - confw - mp * 2, 1);
    draw(k.c, ml.empty() ? "" : ml[0], box.x + ch * 0.22f, box.bottom() - ch * 0.14f, mp, W::Medium, kDim.alpha(a));
    if (sel && e.doc >= 0) draw(k.c, "↵ open source", box.right() - ch * 0.22f, box.y + ch * 0.32f, mp, W::Bold, k.pal.hot.alpha(a), 2);
    if (!conf.empty()) draw(k.c, conf, box.right() - ch * 0.22f, box.bottom() - ch * 0.14f, mp, W::Medium, kDim.alpha(a), 2);
  }
  if (static_cast<int>(f.items.size()) > per)
    draw(k.c, std::to_string(pick + 1) + " / " + std::to_string(f.items.size()), k.cx, k.y(0.91f), k.H * 0.018f, W::Medium, kDim, 1);
}

void s_outro(Ctx& k) {
  const J* s = &k.rep.stats;
  kicker(k, "That was your " + std::to_string(k.rep.year), 0.20f);
  hero(k, "See you in " + std::to_string(k.rep.year + 1), k.y(0.36f), k.H * 0.13f, k.pal.hot);
  std::vector<std::pair<std::string, std::string>> a, b;
  if (double v = num(s, {"activity", "activeDays"})) a.push_back({fmt_int(v), "days you showed up"});
  if (double v = num(s, {"git", "total"})) a.push_back({fmt_int(v), "commits"});
  if (double v = num(s, {"agents", "prompts"})) a.push_back({fmt_int(v), "agent prompts"});
  if (double v = num(s, {"activity", "streak", "days"})) b.push_back({fmt_int(v), "day streak"});
  if (std::string p = str(s, {"activity", "persona", "name"}); !p.empty()) b.push_back({p, "your clock"});
  size_t ev = 0;
  for (auto& f : k.rep.fields) ev += f.items.size();
  if (ev) b.push_back({fmt_int(ev), "evidence spans"});
  stat_row(k, a, k.y(0.56f), 0.3f);
  stat_row(k, b, k.y(0.72f), 0.5f);
  if (!k.rep.requests.empty()) {
    double tok = 0;
    for (auto& r : k.rep.requests) tok += r.input_tokens;
    const std::string line = "Landmark " + k.rep.model + " · " + std::to_string(k.rep.requests.size()) + " requests · " + fmt_int(tok) +
                             " input tokens · release " + k.rep.requests[0].release;
    rise(k, line, k.cx, k.y(0.82f), fit(line, k.H * 0.019f, W::Medium, k.W * 0.64f), W::Medium, kDim, 1, 0.8f);
  }
}

// ---------- inspector ----------

void inspector(Canvas& c, Font& mono0, Rect r, const Report& rep, const Field& f, const Evidence& e, float t, const Palette& pal) {
  c.rect(r, Color{4, 3, 8, 0.82f});
  const float H = r.h;
  Font& mono = mono0.scaled(1.3f);
  const Rect box{r.x + r.w * 0.06f, r.y + H * 0.08f, r.w * 0.88f, H * 0.82f};
  c.rect(box, rgb(0x110f18), H * 0.02f);
  c.border(box, pal.hot.alpha(0.8f), H * 0.02f, std::max(2.f, H * 0.002f));
  const float pad = H * 0.035f;
  chip(c, rep.mode == "sample" ? "SAMPLE EVIDENCE" : "SOURCE EVIDENCE · returned by Landmark", box.x + pad, box.y + pad + H * 0.01f, H * 0.017f, pal.hot, kBg);
  draw(c, f.label, box.right() - pad, box.y + pad + H * 0.01f, H * 0.019f, W::Semibold, kDim, 2);
  const float qpx = fit("“" + e.value + "”", H * 0.045f, W::Heavy, box.w - pad * 2);
  draw(c, "“" + e.value + "”", box.x + pad, box.y + pad + H * 0.075f, qpx, W::Heavy, kText);
  const Doc& d = rep.docs[e.doc];

  // code points → byte offsets, and lines
  std::vector<size_t> cpb;  // byte offset of each code point
  for (size_t i = 0; i < d.text.size(); ++i)
    if ((static_cast<unsigned char>(d.text[i]) & 0xC0) != 0x80) cpb.push_back(i);
  cpb.push_back(d.text.size());
  const int ncp = static_cast<int>(cpb.size()) - 1;
  std::vector<int> line_start{0};
  for (int i = 0; i < ncp; ++i) if (d.text[cpb[i]] == '\n') line_start.push_back(i + 1);
  int li = 0;
  while (li + 1 < static_cast<int>(line_start.size()) && line_start[li + 1] <= e.start) ++li;
  std::string where = d.path.empty() ? d.label : d.label + "  ·  " + d.path;
  where += "  ·  line " + std::to_string(li + 1);
  if (li < static_cast<int>(d.meta.size())) {
    const LineMeta& m = d.meta[li];
    if (!m.hash.empty()) where += "  ·  " + m.repo + " commit " + m.hash;
    if (!m.tool.empty()) where += "  ·  " + m.tool + " session";
    if (!m.day.empty()) where += "  ·  " + month_day(m.day);
  } else if (!d.date_label.empty()) where += "  ·  " + d.date_label;
  draw(c, where, box.x + pad, box.y + pad + H * 0.115f, fit(where, H * 0.02f, W::Medium, box.w - pad * 2), W::Medium, kDim);

  // passage, monospace, wrapped
  const Rect pass{box.x + pad, box.y + H * 0.2f, box.w - pad * 2, box.h - H * 0.31f};
  c.rect(pass, rgb(0x07060b), H * 0.012f);
  const float adv = mono.advance(), lh = mono.line_height();
  const int cols = std::max(20, static_cast<int>((pass.w - adv * 8) / adv));
  struct Seg { int line, s, e; bool first; };
  std::vector<Seg> segs;
  const int from = std::max(0, li - 8), to = std::min(static_cast<int>(line_start.size()) - 1, li + 12);
  for (int l = from; l <= to; ++l) {
    const int s = line_start[l], en = l + 1 < static_cast<int>(line_start.size()) ? line_start[l + 1] - 1 : ncp;
    if (en <= s) { segs.push_back({l, s, s, true}); continue; }
    for (int a = s; a < en; a += cols) segs.push_back({l, a, std::min(en, a + cols), a == s});
  }
  const int vis = std::max(1, static_cast<int>((pass.h - lh) / lh));
  int hit = 0;
  for (size_t i = 0; i < segs.size(); ++i) if (e.start >= segs[i].s && e.start < std::max(segs[i].e, segs[i].s + 1)) { hit = static_cast<int>(i); break; }
  const int off = std::max(0, std::min(hit - vis / 3, static_cast<int>(segs.size()) - vis));
  const int shown = std::min(vis, static_cast<int>(segs.size()) - off);
  float y = pass.y + lh * 0.5f + std::max(0.f, (vis - shown) * lh / 2);
  const int hi_end = e.start + static_cast<int>(std::ceil((e.end - e.start) * ease(t / 0.7f)));
  for (int i = off; i < off + shown; ++i) {
    const Seg& g = segs[i];
    const bool on_line = g.line == li || (e.end > line_start[g.line] && e.start < (g.line + 1 < static_cast<int>(line_start.size()) ? line_start[g.line + 1] : ncp));
    if (g.first) {
      const std::string n = std::to_string(g.line + 1);
      mono.draw(c, n, pass.x + adv * (6 - n.size()), y, on_line ? pal.hot : rgb(0x4a4560));
    }
    const float tx = pass.x + adv * 8;
    // highlight first, then text over it
    const int hs = std::max(g.s, e.start), he = std::min(g.e, hi_end);
    if (he > hs) {
      const Rect hr{tx + adv * (hs - g.s) - adv * 0.15f, y - lh * 0.05f, adv * (he - hs) + adv * 0.3f, lh * 0.98f};
      c.dot(hr.x + hr.w / 2, hr.y + hr.h / 2, std::min(hr.w, hr.h) * 0.6f, pal.hot.alpha(0.25f), 0.7f);
      c.rect(hr, pal.hot, lh * 0.18f);
    }
    const std::string seg = d.text.substr(cpb[g.s], cpb[g.e] - cpb[g.s]);
    // draw in up to three runs so the highlighted part is dark on lime
    auto run = [&](int a, int b, Color col, bool bold) {
      if (b <= a) return;
      mono.draw(c, d.text.substr(cpb[a], cpb[b] - cpb[a]), tx + adv * (a - g.s), y, col, bold);
    };
    const Color body = on_line ? kText : rgb(0x8a84a3);
    if (he > hs) { run(g.s, hs, body, false); run(hs, he, kBg, true); run(he, g.e, body, false); }
    else run(g.s, g.e, body, false);
    (void)seg;
    y += lh;
  }

  // facts
  const Request* req = nullptr;
  for (auto& q : rep.requests) if (q.id == e.extraction_id) req = &q;
  std::string facts = "span " + std::to_string(e.start) + "–" + std::to_string(e.end) + " (code points)";
  facts += "   confidence " + (e.confidence >= 0 ? std::to_string(e.confidence).substr(0, 5) : std::string("n/a"));
  facts += "   extraction " + (e.extraction_id.size() > 8 ? e.extraction_id.substr(0, 8) : e.extraction_id);
  if (req) facts += "   release " + req->release.substr(0, 16);
  draw(c, facts, box.x + pad, box.bottom() - H * 0.06f, fit(facts, H * 0.02f, W::Semibold, box.w - pad * 2), W::Semibold, kText);
  const std::string note = rep.mode == "sample" ? "This example highlights a passage in fictional sample data." :
      "The highlight shows the exact passage Landmark returned. Confidence is not a probability.";
  draw(c, note, box.x + pad, box.bottom() - H * 0.03f, fit(note, H * 0.017f, W::Regular, box.w - pad * 2), W::Regular, kDim);

}

void chrome(Canvas& c, Rect r, const App& app, const std::vector<Slide>& slides, double now) {
  const float H = r.h, W = r.w;
  const float sx = r.x + W * 0.03f, sw = W * 0.94f, gap = H * 0.006f;
  const int n = static_cast<int>(slides.size());
  const float seg = (sw - gap * (n - 1)) / n, sy = r.y + H * 0.978f, sh = std::max(2.f, H * 0.003f);
  for (int i = 0; i < n; ++i) {
    const float x = sx + i * (seg + gap);
    c.rect({x, sy, seg, sh}, Color{255, 255, 255, 0.18f}, sh / 2);
    float fill = i < static_cast<int>(app.slide) ? 1 : i > static_cast<int>(app.slide) ? 0 : clamp01(static_cast<float>(now - app.slide_at) / (app.autoplay ? 5.5f : 1.2f));
    if (fill > 0) c.rect({x, sy, seg * fill, sh}, kText, sh / 2);
  }
  draw(c, "MAC WRAPPED " + std::to_string(app.report.year), sx, r.y + H * 0.052f, H * 0.02f, W::Heavy, kText);
  std::string mode;
  Color mc;
  if (app.report.partial) mode = "PARTIAL REPORT · SOME REQUESTS FAILED", mc = rgb(0xffbc78);
  else if (app.report.mode == "sample") mode = "SAMPLE DATA", mc = rgb(0xc6b6ff);
  else if (app.report.replayed && app.report.mode == "live") mode = "SAVED LIVE REPORT · " + app.report.created.substr(0, 10), mc = rgb(0x5ef2ff);
  else if (app.report.mode == "live") mode = "LIVE · LANDBASE LANDMARK", mc = rgb(0x1ed760);
  else mode = "LOCAL STATS ONLY", mc = kDim;
  chip(c, mode, sx + sw, r.y + H * 0.052f, H * 0.016f, mc, kBg, 2);
  const Slide& s = slides[app.slide];
  const float by = r.bottom() - H * 0.046f, px = std::min(H * 0.017f, W * 0.017f);
  if (s.kind != Kind::Intro && s.kind != Kind::Outro) {
    c.dot(sx + px * 0.4f, by - px * 0.35f, px * 0.3f, s.local ? kDim : kLime, 0.6f);
    draw(c, s.local ? "Local stats" : "Landmark evidence", sx + px * 1.2f, by, px, W::Semibold, s.local ? kDim : kLime);
  }
  const std::string keys = s.kind == Kind::Evidence
      ? (W > H*1.5f ? "← → slides    ↑ ↓ pick    tab next    enter source    q quit" : "← → slides    ↑ ↓ pick    enter source    q quit")
      : "← → or space    q quit";
  draw(c, keys, sx + sw, by, px, W::Medium, kDim, 2);
}

void draw_slide(Canvas& c, Font& mono, Rect r, App& app, const std::vector<Slide>& slides, int idx, float t) {
  const Slide& s = slides[idx];
  const Palette& pal = kPalettes[idx % kPaletteCount];
  const bool bright = s.kind == Kind::Intro || s.kind == Kind::Outro;
  Art art = bright ? Art::Halo : idx % 2 ? Art::Waves : Art::Bloom;
  paint_art(c, r, art, t + idx*2.f, bright ? 1.f : s.kind == Kind::Evidence ? 0.44f : 0.8f);
  Ctx k{c, mono, r, t, app.report, app, pal, r.h, r.w, r.x + r.w / 2};
  switch (s.kind) {
    case Kind::Intro: s_intro(k); break;
    case Kind::Days: s_days(k); break;
    case Kind::Commits: s_commits(k); break;
    case Kind::Agents: s_agents(k); break;
    case Kind::Clock: s_clock(k); break;
    case Kind::Projects: s_projects(k); break;
    case Kind::Languages: s_languages(k); break;
    case Kind::Shell: s_shell(k); break;
    case Kind::Evidence: s_evidence(k, app.report.fields[s.field], s.field, idx == static_cast<int>(app.slide) ? app.pick : 0); break;
    case Kind::Outro: s_outro(k); break;
  }
}

}  // namespace

Node wrapped_view(Ui& ui, App& app) {
  static std::vector<Slide> slides;
  static const Report* built_for = nullptr;
  if (built_for != &app.report || slides.empty()) { slides = build(app.report); built_for = &app.report; }
  const int n = static_cast<int>(slides.size());
  auto go = [&](int d) {
    const int to = std::clamp(static_cast<int>(app.slide) + d, 0, n - 1);
    if (to == static_cast<int>(app.slide)) return;
    app.prev_slide = static_cast<int>(app.slide), app.prev_at = ui.now;
    app.slide = static_cast<size_t>(to), app.slide_at = ui.now, app.pick = 0;
  };
  const Slide& cur = slides[app.slide];
  const Field* field = cur.kind == Kind::Evidence ? &app.report.fields[cur.field] : nullptr;
  if (app.inspecting) {
    if (ui.pressed(Key::Escape) || ui.pressed(Key::Enter) || ui.pressed('q') || ui.pressed(Key::Backspace)) app.inspecting = false;
    else if (field && (ui.pressed(Key::Right) || ui.pressed(Key::Left) || ui.pressed(Key::Down) || ui.pressed(Key::Up))) {
      const int dir = ui.pressed(Key::Right) || ui.pressed(Key::Down) ? 1 : -1;
      const int m = static_cast<int>(field->items.size());
      for (int step = 1; step <= m; ++step) {
        const int i = ((app.pick + dir * step) % m + m) % m;
        if (field->items[i].doc >= 0) { app.pick = i; app.inspect_at = ui.now; break; }
      }
    }
  } else {
    if (ui.pressed('q') || ui.pressed(Key::Escape)) ui.quit();
    if (ui.pressed(Key::Right) || ui.pressed(' ') || ui.pressed('l') || ui.pressed('n')) go(1);
    if (ui.pressed(Key::Left) || ui.pressed('h') || ui.pressed('p')) go(-1);
    if (ui.pressed(Key::Home)) go(-n);
    if (field && !field->items.empty()) {
      const int m = static_cast<int>(field->items.size());
      const int cols = ui.width > ui.height * 1.5f ? 2 : 1;
      if (ui.pressed(Key::Down) || ui.pressed('j')) app.pick = std::min(m - 1, app.pick + cols);
      if (ui.pressed(Key::Up) || ui.pressed('k')) app.pick = std::max(0, app.pick - cols);
      if (cols == 2 && ui.pressed(Key::Tab)) app.pick = (app.pick + 1) % m;
      if (ui.pressed(Key::Enter) && field->items[app.pick].doc >= 0) app.inspecting = true, app.inspect_at = ui.now;
    } else if (ui.pressed(Key::Enter)) go(1);
    if (app.autoplay && ui.now - app.slide_at > 5.5) go(1);
  }
  ui.next_frame(1 / 60.0);
  const double now = ui.now;
  return custom(-1, -1, [&app, now](Paint& p, Rect r) {
    const float t = static_cast<float>(now - app.slide_at);
    const float tt = static_cast<float>(now - app.prev_at);
    constexpr float kTrans = 0.45f;
    if (app.prev_slide >= 0 && tt < kTrans) {
      const bool fwd = app.prev_slide < static_cast<int>(app.slide);
      const float e = ease(tt / kTrans);
      const float edge = r.x + r.w * (fwd ? 1 - e : e);
      p.canvas.push_clip(fwd ? Rect{r.x, r.y, edge - r.x, r.h} : Rect{edge, r.y, r.right() - edge, r.h});
      draw_slide(p.canvas, p.font, r, app, slides, app.prev_slide, static_cast<float>(now - app.prev_at) + 3);
      p.canvas.pop_clip();
      p.canvas.push_clip(fwd ? Rect{edge, r.y, r.right() - edge, r.h} : Rect{r.x, r.y, edge - r.x, r.h});
      draw_slide(p.canvas, p.font, r, app, slides, static_cast<int>(app.slide), t);
      p.canvas.pop_clip();
      const float band = r.w * 0.04f * std::sin(e * 3.14159f);
      for (int i = -24; i < 24; ++i) {
        const float u = i / 24.f;
        const Color tint = mix(rgb(0x9fffff), rgb(0xff475d), std::abs(u));
        p.canvas.rect({edge+band*u, r.y, band/24+1, r.h}, tint.alpha(1-std::abs(u)));
      }
    } else {
      draw_slide(p.canvas, p.font, r, app, slides, static_cast<int>(app.slide), t);
    }
    chrome(p.canvas, r, app, slides, now);
    const Slide& s = slides[app.slide];
    if (app.inspecting && s.kind == Kind::Evidence) {
      const Field& f = app.report.fields[s.field];
      if (app.pick < static_cast<int>(f.items.size()) && f.items[app.pick].doc >= 0)
        inspector(p.canvas, p.font, r, app.report, f, f.items[app.pick], static_cast<float>(now - app.inspect_at), kPalettes[app.slide % kPaletteCount]);
    }
  });
}

}  // namespace mw
