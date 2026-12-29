// Reading the engine's JSON, and running the engine.
#include <sys/stat.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <crt_externs.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#include "app.hpp"

namespace mw {
using namespace axtui;

namespace {
std::string home() { const char* h = std::getenv("HOME"); return h ? h : "."; }
std::string state_dir() { std::string d = home() + "/.mac-wrapped"; ::mkdir(d.c_str(), 0700); return d; }

bool read_file(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream s;
  s << in.rdbuf();
  out = s.str();
  return true;
}

const char* kFieldOrder[] = {"projects", "shipped", "goals", "tools", "preferences"};
const char* kFieldLabel[] = {"Projects you named", "Things you said you built", "Goals & ideas you wrote down", "Tools you mentioned", "Preferences you stated"};
}  // namespace

void read_docs(const J& arr, std::vector<Doc>& out) {
  for (const J& d : arr.items) {
    Doc doc;
    doc.id = static_cast<int>(d.num("id"));
    doc.kind = d.str("kind"), doc.label = d.str("label"), doc.path = d.str("path"), doc.date_label = d.str("dateLabel");
    doc.text = d.str("text");
    doc.undated = d.flag("undated"), doc.trimmed = d.flag("trimmed");
    if (const J* m = d.get("lineMeta"); m && m->kind == J::Kind::Array)
      for (const J& l : m->items) doc.meta.push_back({l.str("day"), l.str("tool"), l.str("session"), l.str("hash"), l.str("repo")});
    out.push_back(std::move(doc));
  }
}

bool load_report(const std::string& file, Report& r, std::string& error) {
  std::string text;
  if (!read_file(file, text)) return error = "can't read " + file, false;
  J j;
  if (!wire::parse(text, j) || j.str("app") != "mac-wrapped") return error = file + " isn't a Mac Wrapped report", false;
  r = Report{};
  r.file = file;
  r.year = static_cast<int>(j.num("year"));
  r.mode = j.str("mode"), r.created = j.str("createdAt");
  if (const J* s = j.get("stats")) r.stats = *s;
  if (const J* p = j.get("problems"); p && p->kind == J::Kind::Array)
    for (const J& x : p->items) r.problems.push_back(x.s);
  if (const J* sent = j.get("sent"); sent && sent->kind == J::Kind::Object)
    if (const J* docs = sent->get("docs")) read_docs(*docs, r.docs);
  if (const J* lm = j.get("landmark"); lm && lm->kind == J::Kind::Object) {
    r.model = lm->str("model");
    if (auto errors = lm->get("errors")) r.partial = !errors->items.empty();
    if (const J* q = lm->get("requests"))
      for (const J& x : q->items) {
        Request rq{x.str("id"), x.str("model_release"), 0};
        if (const J* u = x.get("usage")) rq.input_tokens = u->num("input_tokens");
        r.requests.push_back(rq);
      }
    const J* fields = lm->get("fields");
    for (int i = 0; i < 5 && fields; ++i) {
      const J* f = fields->get(kFieldOrder[i]);
      if (!f) continue;
      Field fd{kFieldOrder[i], kFieldLabel[i], f->str("status"), {}};
      if (const J* items = f->get("items"))
        for (const J& it : items->items) {
          Evidence e;
          e.value = it.str("value"), e.extraction_id = it.str("extractionId");
          e.doc = it.get("docId") && it.get("docId")->kind == J::Kind::Number ? static_cast<int>(it.num("docId")) : -1;
          e.start = static_cast<int>(it.num("start")), e.end = static_cast<int>(it.num("end"));
          e.mentions = static_cast<int>(it.num("mentions", 1));
          e.confidence = it.get("confidence") && it.get("confidence")->kind == J::Kind::Number ? it.num("confidence") : -1;
          fd.items.push_back(std::move(e));
        }
      r.fields.push_back(std::move(fd));
    }
  }
  r.ok = true;
  return true;
}

// ---------- engine ----------

std::string engine_path() {
  if (const char* e = std::getenv("MW_ENGINE")) return e;
  return MW_ENGINE;
}

static std::string node_binary() {
  if (const char* n = std::getenv("MW_NODE")) return n;
  for (const char* p : {"/opt/homebrew/bin/node", "/usr/local/bin/node", "/usr/bin/node"})
    if (::access(p, X_OK) == 0) return p;
  return "node";
}

// A private, full-duplex channel avoids shell quoting and credential files.
static FILE* launch(const std::string& cmd, const std::string& request, pid_t& pid) {
  int fd[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, fd)) return nullptr;
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addclose(&actions, fd[0]);
  posix_spawn_file_actions_adddup2(&actions, fd[1], STDIN_FILENO);
  posix_spawn_file_actions_adddup2(&actions, fd[1], STDOUT_FILENO);
  posix_spawn_file_actions_addclose(&actions, fd[1]);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  std::string node = node_binary(), engine = engine_path(), command = cmd;
  char* args[] = {node.data(), engine.data(), command.data(), nullptr};
  int rc = posix_spawnp(&pid, node.c_str(), &actions, nullptr, args, *_NSGetEnviron());
  posix_spawn_file_actions_destroy(&actions);
  close(fd[1]);
  if (rc) { close(fd[0]); return nullptr; }
  int yes = 1;
  setsockopt(fd[0], SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
  size_t sent = 0;
  while (sent < request.size()) {
    auto n = write(fd[0], request.data() + sent, request.size() - sent);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    sent += n;
  }
  shutdown(fd[0], SHUT_WR);
  FILE* stream = fdopen(fd[0], "r");
  if (!stream) { close(fd[0]); waitpid(pid, nullptr, 0); }
  return stream;
}

void Engine::start(Ui& ui, const std::string& cmd, const std::string& request, std::function<void(const J&)> on_event) {
  busy_ = true;
  Ui* u = &ui;
  std::thread([this, cmd, request, u, on_event]() {
    pid_t pid = 0;
    FILE* f = launch(cmd, request, pid);
    if (!f) {
      J e = J::object(); e.set("event", "error"); e.set("message", "couldn't start node");
      u->post([on_event, e] { on_event(e); });
      busy_ = false;
      return;
    }
    std::string buf;
    char chunk[65536];
    bool finished = false;
    auto flush = [&](bool all) {
      size_t nl;
      while ((nl = buf.find('\n')) != std::string::npos || (all && !buf.empty())) {
        std::string l = nl == std::string::npos ? buf : buf.substr(0, nl);
        buf.erase(0, nl == std::string::npos ? buf.size() : nl + 1);
        J j;
        if (!wire::parse(l, j)) { j = J::object(); j.set("event", "log"); j.set("message", l); }
        if (j.str("event") == "error" || j.str("event") == "done" || j.str("event") == "scanned") finished = true;
        u->post([on_event, j] { on_event(j); });
        wake();
      }
    };
    while (auto n = ::read(fileno(f), chunk, sizeof chunk)) {
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) break;
      buf.append(chunk, n);
      flush(false);
    }
    flush(true);
    std::fclose(f);
    waitpid(pid, nullptr, 0);
    busy_ = false;
    J d = J::object(); d.set("event", finished ? "exit" : "error");
    if (!finished) d.set("message", "Wrapped engine stopped unexpectedly. Check Node.js 18 or later is installed.");
    u->post([on_event, d] { on_event(d); });
    wake();
  }).detach();
}

// ---------- selection ----------

void save_selection(const Selection& s) {
  J o = J::object();
  o.set("git", s.git); o.set("agents", s.agents); o.set("history", s.history); o.set("notes", s.notes); o.set("authors", s.authors);
  o.set("git_on", s.git_on); o.set("agents_on", s.agents_on); o.set("history_on", s.history_on); o.set("notes_on", s.notes_on);
  std::ofstream f(state_dir() + "/ui-selection.json", std::ios::binary);
  f << wire::dump(o);
}

bool load_selection(Selection& s) {
  std::string text;
  J o;
  if (!read_file(state_dir() + "/ui-selection.json", text) || !wire::parse(text, o)) return false;
  s.git = o.str("git"), s.agents = o.str("agents"), s.history = o.str("history"), s.notes = o.str("notes"), s.authors = o.str("authors");
  s.git_on = o.flag("git_on"), s.agents_on = o.flag("agents_on"), s.history_on = o.flag("history_on"), s.notes_on = o.flag("notes_on");
  return true;
}

}  // namespace mw
