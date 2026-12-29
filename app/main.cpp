// wrapped: Spotify Wrapped for your Mac, drawn with AXTUI.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <unistd.h>

#include "app.hpp"
#include "axtui/test.hpp"

using namespace axtui;
using namespace mw;

namespace {
const char* kHelp =
    "wrapped: Spotify Wrapped for your Mac, with Landbase Landmark.\n\n"
    "  wrapped                     choose sources, review what's sent, then your Wrapped\n"
    "  wrapped --login             save or replace your Landmark key in macOS Keychain\n"
    "  wrapped --replay [file]     open the last saved report (no API call)\n"
    "  wrapped --sample            fictional sample data, clearly labelled (no API call)\n"
    "  --version                   print the installed version\n"
    "  --year <yyyy>               the year (default: this year)\n"
    "  --git <paths>               repositories or roots, comma-separated\n"
    "  --author <names>            your other git names or emails, comma-separated ('' clears)\n"
    "  --agents <paths>            session folders or files, comma-separated\n"
    "  --history <file>            shell history file\n"
    "  --notes <folder>            notes folder\n"
    "  --autoplay                  move to the next slide every 5.5 s\n"
    "  --shot <slide> <file.png>   draw one slide of a report to a picture (with --replay)\n"
    "  --size <cols>x<rows>        the size of that picture\n\n"
    "Needs a terminal with the kitty graphics protocol (Ghostty, kitty, WezTerm, Rex) or AXTUI Desktop.\n"
    "First launch prompts for a key. LANDMARK_API_KEY overrides Keychain.\n";

std::string default_report(int year) {
  const char* h = std::getenv("HOME");
  return std::string(h ? h : ".") + "/.mac-wrapped/report-" + std::to_string(year) + ".json";
}
}  // namespace

int main(int argc, char** argv) {
  mw::App app;
  std::time_t now = std::time(nullptr);
  app.sel.year = std::localtime(&now)->tm_year + 1900;
  load_selection(app.sel);
  std::string replay, shot;
  int shot_slide = 0, cols = 160, rows = 48, inspect_pick = -1;
  bool sample = false, login = false;
  std::string flow;  // --flow <dir>: run the sample flow headless and save a picture of each screen
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool has = i + 1 < argc;
    if (a == "-h" || a == "--help") return std::fputs(kHelp, stdout), 0;
    else if (a == "--version") return std::puts("wrapped " MW_VERSION), 0;
    else if (a == "--login") login = true;
    else if (a == "--year" && has) app.sel.year = std::atoi(argv[++i]);
    else if (a == "--git" && has) app.sel.git = argv[++i];
    else if (a == "--author" && has) app.sel.authors = argv[++i];
    else if (a == "--agents" && has) app.sel.agents = argv[++i];
    else if (a == "--history" && has) app.sel.history = argv[++i];
    else if (a == "--notes" && has) app.sel.notes = argv[++i];
    else if (a == "--replay") replay = has && argv[i + 1][0] != '-' ? argv[++i] : "@default";
    else if (a == "--sample") sample = true;
    else if (a == "--autoplay") app.autoplay = true;
    else if (a == "--shot" && i + 2 < argc) shot_slide = std::atoi(argv[++i]), shot = argv[++i];
    else if (a == "--inspect" && has) inspect_pick = std::atoi(argv[++i]);
    else if (a == "--flow" && has) flow = argv[++i];
    else if (a == "--size" && has) std::sscanf(argv[++i], "%dx%d", &cols, &rows);
    else return std::fprintf(stderr, "wrapped: don't know %s. Try --help\n", a.c_str()), 2;
  }
  // Say so before asking for a key and sources. Other terminals are asked directly when the app starts.
  if (const char* term = std::getenv("TERM_PROGRAM"); term && !std::strcmp(term, "Apple_Terminal") && !login && shot.empty() && flow.empty())
    return std::fputs("wrapped: Terminal.app can't show pictures. Open it in Ghostty, kitty or WezTerm.\n", stderr), 1;
  if (login) return configure_key(app.api_key, true) ? 0 : 1;
  if (replay.empty() && !sample && flow.empty() && shot.empty() && !configure_key(app.api_key, false)) return 1;
  ::unsetenv("LANDMARK_API_KEY");
  if (!replay.empty()) {
    std::string err;
    if (!load_report(replay == "@default" ? default_report(app.sel.year) : replay, app.report, err))
      return std::fprintf(stderr, "wrapped: %s\n", err.c_str()), 1;
    app.report.replayed = true;
    app.screen = mw::App::Screen::Wrapped;
  }
  RunOptions options;
  options.background = kBg;
  options.loop.fps = 60;

  auto view = [&app](Ui& ui) -> Node {
    if (app.screen == mw::App::Screen::Analyzing && app.analyze_done_at >= 0 && ui.now - app.analyze_done_at > 1.4) {
      app.screen = mw::App::Screen::Wrapped;
      app.slide_at = ui.now;
    }
    switch (app.screen) {
      case mw::App::Screen::Scanning: return scanning_view(ui, app);
      case mw::App::Screen::Preview: return preview_view(ui, app);
      case mw::App::Screen::Analyzing: return analyzing_view(ui, app);
      case mw::App::Screen::Wrapped: return wrapped_view(ui, app);
      case mw::App::Screen::Error: return error_view(ui, app);
    }
    return text("", kText);
  };

  if (!shot.empty() && replay.empty()) return std::fputs("wrapped: --shot requires --replay\n", stderr), 2;
  if (!shot.empty()) {  // a picture of one slide, for checking layouts without a terminal
    Tester t(view, TermSize{cols, rows, 17, 36}, options);
    for (int i = 0; i < shot_slide; ++i) t.press(Key::Right);
    t.play(2.5);
    if (inspect_pick >= 0) {
      for (int i = 0; i < inspect_pick; ++i) t.press(Key::Down);
      t.press(Key::Enter);
      t.play(1.5);
    }
    return t.save(shot) ? 0 : 1;
  }
  if (!flow.empty()) {
    Tester t(view, TermSize{cols, rows, 17, 36}, options);
    app.sel.sample = true;
    start_scan(t.ui(), app);
    auto wait_for = [&](mw::App::Screen s, double secs) {
      for (int i = 0; i < secs * 20 && app.screen != s; ++i) { usleep(50000); t.play(0.05); }
      t.play(1.2);
      return app.screen == s;
    };
    bool ok = wait_for(mw::App::Screen::Preview, 30) && t.save(flow + "/preview.png");
    t.press(Key::Enter);
    t.play(0.6);
    ok = ok && t.save(flow + "/analyzing.png");
    ok = ok && wait_for(mw::App::Screen::Wrapped, 30) && t.save(flow + "/wrapped.png");
    std::printf("flow %s, screen %d\n", ok ? "ok" : "FAILED", static_cast<int>(app.screen));
    return ok ? 0 : 1;
  }
  if (!replay.empty()) return run(view, options);
  app.sel.sample = sample;
  if (!sample && !configure_sources(app.sel)) return 0;
  bool started = false;
  return run([&](Ui& ui) {
    if (!started) { started = true; start_scan(ui, app); }
    return view(ui);
  }, options);
}
