// Setup, scanning, preview (what will be sent) and the Landmark step.
#include <sys/stat.h>

#include <cmath>
#include <cstdlib>
#include <cctype>
#include <iostream>
#include <unistd.h>

#include "app.hpp"

namespace mw {
using namespace axtui;

namespace {

std::string home() { const char* h = std::getenv("HOME"); return h ? h : ""; }
bool exists(const std::string& p) {
  std::string q = p;
  if (q.rfind("~/", 0) == 0) q = home() + q.substr(1);
  struct stat st;
  return !q.empty() && ::stat(q.c_str(), &st) == 0;
}
std::vector<std::string> split_paths(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == ',') { if (!cur.empty()) out.push_back(cur); cur.clear(); }
    else if (!(cur.empty() && c == ' ')) cur += c;
  }
  while (!cur.empty() && cur.back() == ' ') cur.pop_back();
  if (!cur.empty()) out.push_back(cur);
  return out;
}

// A layer of moving colour behind a screen.
Node backdrop(Ui& ui, Art art) {
  ui.next_frame(1 / 30.0);
  const float t = static_cast<float>(ui.now);
  return custom(-1, -1, [art, t](Paint& p, Rect r) { paint_art(p.canvas, r, art, t, 0.76f); });
}

// Big display text as a node.
Node display(const std::string& s, float px, W w, Color c, float max_width) {
  const float size = fit(s, px, w, max_width);
  return custom(-1, size * 1.18f, [s, size, w, c](Paint& p, Rect r) { draw(p.canvas, s, r.x + r.w / 2, r.y + size * 0.92f, size, w, c, 1); });
}

bool available(const std::string& path, bool directory, bool allow_file) {
  std::string full = path.rfind("~/", 0) == 0 ? home() + path.substr(1) : path;
  struct stat st{};
  if (stat(full.c_str(), &st) || access(full.c_str(), R_OK)) return false;
  return (directory && S_ISDIR(st.st_mode)) || (allow_file && S_ISREG(st.st_mode));
}

bool ask(const std::string& question, bool& answer) {
  for (;;) {
    std::cerr << "  " << question << (answer ? " [Y/n] " : " [y/N] ") << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) return false;
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos) return true;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    for (char& c : line) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (line == "y" || line == "yes") { answer = true; return true; }
    if (line == "n" || line == "no") { answer = false; return true; }
    std::cerr << "  Please type yes or no.\n";
  }
}
}  // namespace

bool configure_sources(Selection& s) {
  std::cerr << "\n  Mac Wrapped  ·  " << s.year << "\n"
            << "  Choose sources for a local scan. Enter accepts the capital letter.\n"
            << "  You’ll review the text before sending anything to Landmark.\n\n";

  struct Source {
    const char* label;
    const char* flag;
    std::string& path;
    bool& enabled;
    std::string fallback;
    bool directory, file, multiple;
  };
  Source sources[] = {
      {"Git repositories", "--git", s.git, s.git_on, exists("~/Desktop") ? "~/Desktop" : "~/code", true, false, true},
      {"Coding-agent sessions (your prompts)", "--agents", s.agents, s.agents_on, "~/.claude/projects, ~/.codex/sessions", true, true, true},
      {"Shell history (local only)", "--history", s.history, s.history_on, exists("~/.zsh_history") ? "~/.zsh_history" : "~/.bash_history", false, true, false},
      {"Notes", "--notes", s.notes, s.notes_on, "~/notes", true, false, false},
  };
  bool any = false;
  for (auto& source : sources) {
    const bool automatic = source.path.empty();
    const std::string path = automatic ? source.fallback : source.path;
    const auto paths = source.multiple ? split_paths(path) : std::vector<std::string>{path};
    std::string usable;
    for (const auto& p : paths) {
      if (available(p, source.directory, source.file)) {
        if (!usable.empty()) usable += ", ";
        usable += p;
      } else if (!automatic) {
        std::cerr << "  Skipping unavailable path " << p << "\n";
      }
    }
    if (usable.empty()) {
      std::cerr << "  " << source.label << " unavailable. Use " << source.flag << " <path> to choose another location.\n";
      source.enabled = false;
      continue;
    }
    if (!ask("Include " + std::string(source.label) + " from " + usable + "?", source.enabled)) return false;
    if (source.enabled) {
      source.path = usable;
      any = true;
    }
  }
  if (!any) {
    std::cerr << "\n  No sources selected. Nothing will be scanned.\n";
    if (!ask("Try fictional sample data instead?", s.sample) || !s.sample) return false;
  }
  std::cerr << (s.sample ? "\n  Loading sample data…\n" : "\n  Starting local scan…\n");
  return true;
}

// ---------- scanning ----------

Node scanning_view(Ui& ui, App& app) {
  const Theme& th = ui.theme;
  std::vector<Node> rows;
  for (auto& [label, detail] : app.steps)
    rows.push_back(row({text("✓", th.green, true), text(label, th.strong), spacer(), text(detail, th.muted)}).gap(ui.ch * 2));
  if (!app.step_now.empty()) rows.push_back(row({dot_spinner(ui), text(app.step_now, kLime, true)}).gap(ui.ch * 2).center());
  Node content = col({spacer(), display("Reading your year", ui.height * 0.1f, W::Black, kText, ui.width * 0.8f),
                      text("Only the sources you selected. Everything on this screen happens on this Mac.", th.muted).align(Align::Center),
                      space(ui.lh),
                      panel(ui, "Local scan", col(std::move(rows)).gap(ui.lh * 0.4f)).width(std::min(ui.width * 0.7f, ui.ch * 90)),
                      spacer()})
                     .gap(ui.lh * 0.5f).align(Align::Center).pad(ui.ch * 4, ui.lh);
  return layers({backdrop(ui, Art::Halo), std::move(content)});
}

// ---------- preview ----------

Node preview_view(Ui& ui, App& app) {
  const Theme& th = ui.theme;
  Preview& pv = app.preview;
  const J& ev = pv.scanned;
  const J* pr = ev.get("preview");
  const bool sample = ev.flag("sample");
  const bool has_key = !app.api_key.empty();
  if (ui.pressed(' ') && pv.selected < pv.docs.size()) pv.include[pv.selected] = !pv.include[pv.selected];
  // Repack the same code-point lengths as the engine after each toggle.
  double chars = 0, used = 0;
  int requests = 0;
  const auto ndocs = std::count(pv.include.begin(), pv.include.end(), true);
  if (pr) if (const J* pieces = pr->get("pieces")) {
    for (const auto& piece : pieces->items) {
      if (!pv.include.at(static_cast<size_t>(piece.num("doc")))) continue;
      const double len = piece.num("length"), sep = pr->num("separatorLength");
      if (!used || used + sep + len > pr->num("chunkLimit")) { ++requests; used = 0; }
      const double extra = len + (used ? sep : 0);
      chars += extra;
      used += extra;
    }
  }
  if (!has_key && !sample) requests = 0;

  auto send = [&app, &ui, has_key, sample] { start_extract(ui, app, !(has_key || sample)); };
  if (ui.pressed(Key::Enter) || ui.pressed('y')) send();
  if (ui.pressed('l')) start_extract(ui, app, true);
  if (ui.pressed('q') || ui.pressed(Key::Escape)) ui.quit();

  ListOptions lo;
  lo.row_height = ui.lh * 2.4f;
  Node docs = list(ui, "docs", pv.docs.size(), pv.selected, [&](size_t i, bool sel) {
    const Doc& d = pv.docs[i];
    const bool on = pv.include[i];
    const Color kc = d.kind == "agent" ? rgb(0xff8fc2) : d.kind == "git" ? rgb(0x5ef2ff) : kLime;
    const std::string kind = d.kind == "agent" ? "PROMPTS" : d.kind == "git" ? "COMMITS" : "NOTE";
    return col({row({text(on ? "◉" : "○", on ? kLime : th.faint, true), text(kind, on ? kc : th.faint, true), text(d.label, on ? th.strong : th.faint, sel).clip()}).gap(ui.ch),
                row({space(0).width(ui.ch * 2), text(d.date_label, d.undated ? th.amber : th.faint).clip()})});
  }, lo);

  // the selected document's exact text
  Node body = text("", th.fg);
  std::string title = "";
  if (pv.selected < pv.docs.size()) {
    const Doc& d = pv.docs[pv.selected];
    const auto& t = d.text;
    body = text(t, pv.include[pv.selected] ? th.fg : th.faint);
    title = std::string(pv.include[pv.selected] ? (sample ? "SAMPLE · " : has_key ? "WILL BE SENT · " : "LOCAL · ") : "EXCLUDED · ") + d.label;
  }

  std::vector<Node> notsent;
  if (const J* ps = ev.get("problems")) for (const J& x : ps->items) notsent.push_back(text("! " + x.s, th.amber));
  if (const J* ns = ev.get("notSent")) for (const J& x : ns->items) notsent.push_back(text("· " + x.s, th.muted));
  if (pr) if (const J* rm = pr->get("removed"); rm && !rm->items.empty()) {
    notsent.push_back(text(fmt_int(rm->items.size()) + " lines removed: they looked like secrets", th.amber, true));
    for (size_t i = 0; i < rm->items.size() && i < 3; ++i)
      notsent.push_back(text("  " + rm->items[i].str("doc") + ":" + fmt_int(rm->items[i].num("line")) + "  " + rm->items[i].str("kind"), th.faint).clip());
  }
  if (const J* sk = ev.get("skipped")) for (size_t i = 0; i < sk->items.size() && i < 3; ++i)
    notsent.push_back(text("· " + sk->items[i].str("label") + ": " + sk->items[i].str("reason"), th.muted).clip());

  const float width = ui.width - 6*ui.ch;
  const std::string totals = fmt_int(ndocs) + " documents   ·   " + fmt_int(chars) + " characters   ·   about " +
      fmt_int(chars / 3.5) + " tokens   ·   " + std::to_string(requests) + " request" + (requests == 1 ? "" : "s");
  Node header = col({
      display(sample ? "Preview sample data" : has_key ? "Review before sending" : "Local stats only", ui.lh*1.65f, W::Black, kLime, width),
      display(totals, ui.lh*0.72f, W::Semibold, kText, width),
      display("POST " + ev.str("endpoint") + "   ·   " + ev.str("model"), ui.lh*0.62f, W::Medium, kDim, width)
  }).gap(ui.lh*0.12f);
  Node warn = display(sample ? "Fictional data only. Nothing will be sent to Landbase." : !has_key ? "Nothing will be sent. Use wrapped --login to enable Landmark." :
      "Landbase will process the selected text. Exclude anything you want to keep private.",
      ui.lh*0.7f, W::Semibold, sample ? kDim : th.amber, width);
  Node mainrow = row({col({panel(ui, "Documents", std::move(docs)).grow(1.45f), panel(ui, "Not sent", scroll_view(ui, "excluded", col(std::move(notsent)).gap(ui.lh * 0.15f))).grow()})
                          .gap(ui.lh * 0.5f).width(std::min(ui.width * 0.36f, ui.ch * 64)),
                      panel(ui, title, scroll_view(ui, "doctext", std::move(body))).grow()})
                     .gap(ui.ch * 2).grow();
  Node actions = row({spacer(), button(ui, sample ? "Play sample  →" : has_key ? "Send to Landmark  →" : "Continue locally  →", send, true, "send"),
                      !(has_key || sample) ? space(0) : button(ui, "Local stats only", [&app, &ui] { start_extract(ui, app, true); }, false, "local"), spacer()})
                     .gap(ui.ch * 2).center();
  Node hints = display("↑ ↓ document     space include / exclude     tab focus     enter " + std::string(sample ? "play" : has_key ? "send" : "local") +
                       "     l local only     q quit", ui.lh*0.64f, W::Medium, kDim, width);
  return col({std::move(header), std::move(warn), std::move(mainrow), std::move(actions), std::move(hints)})
      .gap(ui.lh * 0.42f).pad(ui.ch * 3, ui.lh * 0.55f);
}

// ---------- the Landmark step ----------

Node analyzing_view(Ui& ui, App& app) {
  const Theme& th = ui.theme;
  ui.next_frame(1 / 60.0);
  const double now = ui.now;
  const double started = app.lm_started;
  const int done = app.lm_done, total = std::max(1, app.lm_total);
  const bool finished = app.analyze_done_at >= 0;
  if (app.local_only && app.error.empty()) {
    return layers({backdrop(ui, Art::Bloom), col({spacer(), display("Your year on this Mac", ui.height*0.09f, W::Black, kLime, ui.width*0.85f),
        display("Local stats only", ui.lh, W::Medium, kDim, ui.width), spacer()})});
  }
  // Lines of the text being read, for the scanning ticker.
  static std::vector<std::string> lines;
  static const Preview* built = nullptr;
  if (built != &app.preview || lines.empty()) {
    built = &app.preview;
    lines.clear();
    for (size_t i = 0; i < app.preview.docs.size(); ++i) {
      if (!app.preview.include[i]) continue;
      const std::string& t = app.preview.docs[i].text;
      size_t a = 0;
      while (a < t.size() && lines.size() < 600) {
        size_t b = t.find('\n', a);
        if (b == std::string::npos) b = t.size();
        if (b - a > 8) lines.push_back(t.substr(a, std::min<size_t>(b - a, 140)));
        a = b + 1;
      }
    }
  }
  Node ticker = custom(-1, -1, [now, started, finished](Paint& p, Rect r) {
    const float lh = p.font.line_height();
    const int vis = static_cast<int>(r.h / lh);
    const double speed = finished ? 0 : (now - started) * 9;
    const int base = lines.empty() ? 0 : static_cast<int>(speed) % static_cast<int>(lines.size());
    const int scan = static_cast<int>(std::fmod(now * 7, std::max(1, vis)));
    for (int i = 0; i < vis && !lines.empty(); ++i) {
      const std::string& l = lines[(base + i) % lines.size()];
      const bool hot = !finished && i == scan;
      if (hot) p.canvas.rect({r.x, r.y + i * lh, r.w, lh}, kLime.alpha(0.9f), lh * 0.2f);
      p.canvas.push_clip({r.x, r.y + i * lh, r.w, lh});
      p.font.draw(p.canvas, l, r.x + lh * 0.3f, r.y + i * lh, hot ? kBg : rgb(0x8a84a3).alpha(i % 3 ? 0.7f : 1));
      p.canvas.pop_clip();
    }
  });
  const bool compact = ui.height < 32*ui.lh || ui.width < 104*ui.ch;
  const float frac = finished ? 1.f : std::min(0.95f, static_cast<float>((done + 1 - std::exp(-(now - started) / 8)) / total));
  Node bar = custom(-1, ui.lh * 0.7f, [frac](Paint& p, Rect r) {
    p.canvas.rect(r, Color{255, 255, 255, 0.08f}, r.h / 2);
    p.canvas.gradient({r.x, r.y, std::max(r.h, r.w * frac), r.h}, kLime, rgb(0x2ee6d6), r.h / 2);
  });
  std::vector<Node> fields;
  static const char* labels[] = {"Projects you named", "Things you said you built", "Goals & ideas you wrote down", "Tools you mentioned", "Preferences you stated"};
  for (int i = 0; i < 5; ++i) {
    std::string right = finished && i < static_cast<int>(app.report.fields.size()) ?
        (app.report.fields[i].items.empty() ? (app.report.fields[i].status == "unclear" ? "unclear" : "not found") : fmt_int(app.report.fields[i].items.size()) + " found") : "…";
    fields.push_back(row({text(labels[i], th.fg).clip(), spacer(), text(right, finished && !app.report.fields.empty() && right != "not found" && right != "unclear" ? kLime : th.faint, true)}));
  }
  const bool sample = app.preview.scanned.flag("sample");
  std::string status = !app.error.empty() ? app.error
                       : finished ? "Done. Opening your Wrapped…"
                       : sample ? "Preparing sample cards…"
                                  : "Request " + std::to_string(std::min(done + 1, total)) + " of " + std::to_string(total) + " · each asks 5 questions of the text";
  Node left = col({text(sample ? "SAMPLE DATA" : "STEP 2", kLime, true), display(sample ? "Building your demo" : "Landmark is reading", ui.height * 0.08f, W::Black, kText, ui.width * 0.39f),
                   compact ? space(0) : text("Landbase Landmark finds the exact spans of your text that answer each question. It returns evidence, not summaries.", th.muted),
                   space(compact ? 0 : ui.lh * 0.5f), std::move(bar), text(status, app.error.empty() ? th.strong : th.red, true), space(compact ? 0 : ui.lh * 0.3f),
                   panel(ui, "Questions", col(std::move(fields)).gap(ui.lh * 0.3f)),
                   app.error.empty() ? space(0) : row({button(ui, "Continue with local stats", [&app, &ui] { start_extract(ui, app, true); }, true, "cont")})})
                  .gap(ui.lh * (compact ? 0.18f : 0.4f)).grow();
  Node right = panel(ui, sample ? "Sample text" : "Text sent to Landmark", std::move(ticker)).grow();
  Node content = row({std::move(left), std::move(right)}).gap(ui.ch * 3).pad(ui.ch * (compact ? 3 : 6), ui.lh * (compact ? 1 : 2)).grow();
  if (ui.pressed('q')) ui.quit();
  return layers({backdrop(ui, Art::Bloom), std::move(content)});
}

Node error_view(Ui& ui, App& app) {
  if (ui.pressed('q') || ui.pressed(Key::Escape) || ui.pressed(Key::Enter)) ui.quit();
  return col({spacer(), text("Something went wrong", ui.theme.red, true).scale(2), text(app.error, ui.theme.fg), spacer(),
              key_hints(ui, {{"q", "quit"}})}).gap(ui.lh).pad(ui.ch * 4, ui.lh * 2);
}

// ---------- engine calls ----------

void start_scan(Ui& ui, App& app) {
  Selection& s = app.sel;
  if (!s.sample) save_selection(s);
  J req = J::object();
  req.set("year", s.year);
  if (s.sample) req.set("sample", true);
  auto arr = [](const std::string& v) { J a = J::array(); for (auto& p : split_paths(v)) a.items.push_back(J(p)); return a; };
  if (s.git_on && !s.git.empty()) req.set("git", arr(s.git)), req.set("authors", arr(s.authors));
  if (s.agents_on && !s.agents.empty()) req.set("agents", arr(s.agents));
  if (s.history_on && !s.history.empty()) req.set("history", s.history);
  if (s.notes_on && !s.notes.empty()) req.set("notes", s.notes);
  app.screen = App::Screen::Scanning;
  app.steps.clear();
  app.step_now = "Starting…";
  App* a = &app;
  app.engine.start(ui, "scan", wire::dump(req), [a](const J& e) {
    const std::string ev = e.str("event");
    if (ev == "progress") {
      const std::string label = e.str("label"), detail = e.str("detail");
      if (label.find("…") != std::string::npos) a->step_now = label;
      else { a->steps.push_back({label, detail}); a->step_now.clear(); }
    } else if (ev == "scanned") {
      a->preview = Preview{};
      a->preview.scanned = e;
      if (const J* p = e.get("preview")) if (const J* d = p->get("docs")) read_docs(*d, a->preview.docs);
      a->preview.include.assign(a->preview.docs.size(), true);
      a->screen = App::Screen::Preview;
      a->step_now.clear();
    } else if (ev == "error") {
      a->error = e.str("message");
      a->screen = App::Screen::Error;
    }
  });
}

void start_extract(Ui& ui, App& app, bool local) {
  J req = J::object();
  if (app.screen == App::Screen::Analyzing && !local) return;
  req.set("scan", app.preview.scanned);
  if (!local && !app.preview.scanned.flag("sample")) req.set("key", app.api_key);
  J ex = J::array();
  for (size_t i = 0; i < app.preview.docs.size(); ++i) if (!app.preview.include[i]) ex.items.push_back(J(app.preview.docs[i].id));
  req.set("exclude", ex);
  app.screen = App::Screen::Analyzing;
  app.local_only = local || std::none_of(app.preview.include.begin(), app.preview.include.end(), [](bool v){ return v; });
  app.error.clear();
  app.lm_done = 0, app.lm_total = local ? 0 : 1, app.lm_started = ui.now, app.analyze_done_at = -1;
  App* a = &app;
  Ui* u = &ui;
  app.engine.start(ui, local ? "local" : "extract", wire::dump(req), [a, u](const J& e) {
    const std::string ev = e.str("event");
    if (ev == "landmark") a->lm_done = static_cast<int>(e.num("done")), a->lm_total = static_cast<int>(e.num("total"));
    else if (ev == "error") a->error = e.str("message");
    else if (ev == "done") {
      std::string err;
      if (load_report(e.str("report"), a->report, err)) {
        a->analyze_done_at = u->now;
        a->slide = 0, a->slide_at = u->now + 1.4, a->prev_slide = -1;
      } else a->error = err;
    }
  });
}

}  // namespace mw
