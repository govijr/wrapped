// Mac Wrapped: the AXTUI front end. Data comes from ../src/engine.js as JSON.
#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "axtui/axtui.hpp"
#include "axtui/face.hpp"
#include "axtui/wire.hpp"

namespace mw {
using axtui::Color;
using axtui::rgb;
using J = axtui::wire::Value;

// ---------- data ----------

struct Evidence {
  std::string value, extraction_id;
  int doc = -1, start = 0, end = 0, mentions = 1;
  double confidence = -1;
};
struct Field {
  std::string key, label, status;
  std::vector<Evidence> items;
};
struct LineMeta { std::string day, tool, session, hash, repo; };
struct Doc {
  int id = 0;
  std::string kind, label, path, date_label, text;
  bool undated = false, trimmed = false;
  std::vector<LineMeta> meta;
};
struct Request { std::string id, release; double input_tokens = 0; };

struct Report {
  bool ok = false, replayed = false, partial = false;
  std::string mode, created, model, file;
  int year = 0;
  J stats;  // see src/stats.js
  std::vector<Doc> docs;
  std::vector<Field> fields;
  std::vector<Request> requests;
  std::vector<std::string> problems;
};
bool load_report(const std::string& file, Report& out, std::string& error);
void read_docs(const J& arr, std::vector<Doc>& out);

// ---------- engine (node) ----------

struct Selection {
  int year = 2026;
  bool git_on = false, agents_on = false, history_on = false, notes_on = false;
  std::string git, agents, history, notes, authors;
  bool sample = false;
};

// Runs `node engine.js <cmd>` in a thread; each JSON line is posted to the UI thread.
class Engine {
 public:
  void start(axtui::Ui& ui, const std::string& cmd, const std::string& request, std::function<void(const J&)> on_event);
  bool busy() const { return busy_; }
 private:
  std::atomic<bool> busy_{false};
};
std::string engine_path();
bool configure_key(std::string& key, bool login);

// ---------- type ----------

enum class W { Black, Heavy, Bold, Semibold, Medium, Regular };
axtui::Face& face(float px, W w = W::Heavy);
// Draws text; returns its width. align: 0 left, 1 centre, 2 right of x.
float draw(axtui::Canvas& c, const std::string& s, float x, float baseline, float px, W w, Color col, int align = 0);
float measure(const std::string& s, float px, W w);
// The largest size up to `px` at which `s` fits in `width`.
float fit(const std::string& s, float px, W w, float width);
std::string fmt_int(double n);
std::string fmt_short(double n);  // 21.8M, 2.2K
std::string month_day(const std::string& iso_day);
std::string hour_label(int h);

// ---------- palette ----------

struct Palette { Color a, b, hot; };
extern const Palette kPalettes[];
extern const int kPaletteCount;
constexpr Color kBg = rgb(0x19181c), kText = rgb(0xf6f3ff), kDim = rgb(0xc4bfce), kLime = rgb(0xf1ff85);

// Animated artwork for the story and setup screens.
enum class Art { Halo, Waves, Bloom };
void paint_art(axtui::Canvas& c, axtui::Rect r, Art art, float t, float strength);
void ornament(axtui::Canvas& c, float x, float y, float size, bool command);


// ---------- screens ----------

struct Preview {
  J scanned;  // the engine's "scanned" event
  std::vector<Doc> docs;
  std::vector<bool> include;
  size_t selected = 0;
};

struct App {
  enum class Screen { Scanning, Preview, Analyzing, Wrapped, Error };
  Screen screen = Screen::Scanning;
  Selection sel;
  Engine engine;
  std::string api_key;
  std::vector<std::pair<std::string, std::string>> steps;  // label, detail
  std::string step_now, error;
  Preview preview;
  int lm_done = 0, lm_total = 0;
  double lm_started = 0, analyze_done_at = -1;
  Report report;
  bool autoplay = false, local_only = false;

  // wrapped state
  size_t slide = 0;
  double slide_at = 0;
  int prev_slide = -1;
  double prev_at = 0;
  int pick = 0;
  bool inspecting = false;
  double inspect_at = 0;
};

bool configure_sources(Selection& s);
axtui::Node scanning_view(axtui::Ui& ui, App& app);
axtui::Node preview_view(axtui::Ui& ui, App& app);
axtui::Node analyzing_view(axtui::Ui& ui, App& app);
axtui::Node wrapped_view(axtui::Ui& ui, App& app);
axtui::Node error_view(axtui::Ui& ui, App& app);

void start_scan(axtui::Ui& ui, App& app);
void start_extract(axtui::Ui& ui, App& app, bool local);
void save_selection(const Selection& s);
bool load_selection(Selection& s);

}  // namespace mw
