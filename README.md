# Mac Wrapped

Spotify Wrapped for your Mac, drawn with real pixels in the terminal. You pick a
year and a few local sources. Mac Wrapped then:

1. computes stats on your Mac, and
2. after you approve the exact text, asks **Landbase Landmark** to pull
   source-backed evidence out of your own prompts, notes and commit messages.

Every Landmark card opens the original passage with the returned span highlighted.

```
setup → local scan → preview of the exact text to send → confirm → Landmark → Wrapped slides → open a card's source
```

There are two parts:

- **`app/`** is the front end, in C++ with [AXTUI](https://github.com/govijr/TUITron),
  which draws real fonts, gradients and charts through the kitty graphics protocol.
- **`src/`** is the data engine, in Node with no dependencies. It reads sources,
  computes stats and calls Landmark. The app runs it as a subprocess, sending a
  JSON request on stdin and reading one JSON event per line back.

## Install

With Homebrew:

```sh
brew install govijr/tap/wrapped
```

Or with curl, which installs under `~/.local` after verifying the download's checksum:

```sh
curl -fsSL https://raw.githubusercontent.com/govijr/wrapped/main/install.sh | sh
```

You need:

- macOS 13 or later, on Apple silicon or Intel.
- Node.js 18+ (Homebrew installs it for you), and `git` for repository stats.
- A terminal with the kitty graphics protocol: Ghostty, kitty, WezTerm or Rex. You
  can also run it in its own window with AXTUI Desktop (`axtui run`).
  macOS Terminal.app can't show it.
- SF Pro Display gives the best type. Without it, the app falls back to Avenir
  Next and then Helvetica Neue.

### From source

This needs CMake 3.20+ and a C++20 compiler (Xcode command line tools). Run
`npm run install:local` to build the app and install it under `~/.local`. The
build downloads a pinned commit of AXTUI; set `AXTUI_DIR` to use a local tree.

## First run

Run `wrapped` to get started. Paste a Landmark key with **Run extractions** access
at the hidden prompt. The CLI saves it in macOS Keychain under `wrapped.landmark`.
If Keychain lookup is unavailable, the prompt offers session-only use. Press
Enter without a key for local stats. Use `wrapped --login` to replace the saved
key. A key is authenticated only when you approve a live extraction.

`LANDMARK_API_KEY` overrides the saved key and skips the prompt. The CLI ignores
.env files. Sample, replay, help and screenshot commands skip credential setup.
Use `npm test` for offline API tests. Run `npm run install:local` again after
source changes to update the installed copy.

## Run

| | |
|---|---|
| `wrapped` | setup → scan → preview → Landmark → Wrapped |
| `wrapped --replay` | re-open the last saved report (`~/.mac-wrapped/report-<year>.json`), with no API call |
| `wrapped --sample` | fictional sample data for UI work, with no API call |
| `--year 2026` | the year to wrap |
| `--autoplay` | advance slides every 5.5 s |
| `--replay <file> --shot <n> out.png [--inspect <card>]` | save a picture of slide *n*, without a terminal |

**Setup.** Run `wrapped` for this year or `wrapped --year 2025` for a different year.
Answer each source prompt with `y` or `n`. Enter accepts the capitalized default.
The local scan starts after the last answer. If you decline every source,
you can try the sample or exit without scanning. Your previous scan choices
are remembered in `~/.mac-wrapped/ui-selection.json`.

Commits made under another name or email count once you add it with
`--author "<name or email>"` (comma-separated). It is remembered.

Use `--git <paths>`, `--agents <paths>`, `--history <file>`, or `--notes <folder>`
to override the displayed locations. Git and agent paths accept comma-separated lists.

**Preview.** This screen lists every document that will be sent and shows its
exact text, along with the endpoint, size, token estimate and request count. It
also lists what is not sent, including lines removed because they looked like
secrets. Use `space` to exclude a document, `enter` to send, and `l` to keep local
stats only.

**Wrapped.** Use `← →` or `space` to move between slides. On evidence slides, `↑ ↓`
picks a card and `enter` opens its source. In the source view, `← →` steps
through evidence and `esc` goes back. `q` quits.

For a recording, run once for real, then use `--replay` for every retake. That
keeps the live results without paying for another API call. A replayed report is
badged **SAVED LIVE REPORT · date**.

## Sources

| source | where | used for | sent to Landmark? |
|---|---|---|---|
| Git | a repo, or a folder: repos are found up to 3 levels down (`node_modules`, `Library`, `build` etc. skipped) | commits, repos, new projects started, lines added/removed, languages, weekday, streak | **commit subjects only** (up to 600 distinct ones) |
| Coding-agent sessions | `~/.claude/projects` (Claude Code), `~/.codex/sessions` (Codex), or `.json` exports | prompts, sessions, tokens written, models, busiest day, longest session, per-project prompts | **a selection of your own prompts** (see below) |
| Shell history | one file: zsh extended, bash with `#ts`, fish, or plain | top commands | **never** |
| Notes | `.md` `.markdown` `.txt` in one folder | notes per year | yes (dated in the year, plus undated) |

### Agent sessions

Only your own typed prompts are read as text. Assistant replies, tool output,
subagent transcripts, and messages injected by the tools (system reminders,
`AGENTS.md`, environment context) are skipped. From assistant lines, only
timestamps, model names and output-token counts are taken.

The parsed sessions are cached in `~/.mac-wrapped/cache/agents.json`, keyed by
file size and modification time. That makes rescans fast. Delete the folder to
clear it.

Prompts are chosen for Landmark like this:

- Prompts under 30 or over 700 characters are left out, along with code, logs and
  pasted text.
- The rest are ranked by first-person statements and build, plan and preference
  words.
- Prompts are then picked in turn from each project, until about 70,000
  characters are chosen.

The preview shows how many prompts were left out and why.

### Dates

- **Git** uses the author date in local time. Only your commits count, matched by
  the repo's `user.email` or `user.name`. If none match, none are
  counted and the preview says so; `--author` adds your other names. The same commit found in two clones counts once. Lines in
  lockfiles, generated files and vendored folders are not counted, and neither
  are commits that change more than 15,000 lines (imports).
- **Shell history** without timestamps is labeled **UNDATED** and is never counted
  as the selected year.
- **Notes** are dated only by front-matter `date:`/`created:` or a `YYYY-MM-DD`
  filename. File modification times are not trusted.
- **Agent history** only goes back as far as the tools keep it on your Mac.

## What Landmark does here

Only the reviewed documents are packed into requests. Excluding a document cannot add new text.
Each request sends one `state` of at most 40,000 code points, about 10k tokens.
That is well under landmark-1's 131,072-token limit. Each request asks five list
fields at once: `projects`, `shipped`, `goals`, `tools` and `preferences`.

There's no batch endpoint, so larger selections are split on line boundaries into
several requests, with at most 2 in flight. For each item, Landmark returns
`spans` as `[start, end)` **Unicode code point** offsets into `state`. Mac Wrapped
maps them back to the document and line, along with the session date or commit,
and highlights that exact text. Identical values become one card with a mention
count. An empty field shows **Not found**, or
**Unclear** when Landmark marked its answer ambiguous or invalid. Nothing is invented to fill the gap.

Landmark returns spans of your own text. It doesn't summarize or infer. Its
confidence score is not a calibrated probability. An empty result means no
evidence was found, not that none exists.

The adapter is `src/landmark.js`. It calls `POST /extractions` with
`{model, state, fields}` and a Bearer key, with a 330 s timeout. It retries only
the cases the docs mark as safe: 429, and 503 responses that did not run. Errors say when a request may have
been charged, and include the request IDs Landbase support asks for.

## Privacy

- Only the paths you turn on are read.
- Nothing leaves your Mac until you press enter on the preview screen. **The text
  you approve is sent to Landbase and processed there.**
- Before the preview, lines that look like credentials are replaced and listed.
  This covers API keys, tokens, JWTs, private keys, passwords in URLs, `secret=`
  style assignments and long high-entropy strings. The filter is a heuristic, so
  read the preview.
- These are never sent: shell history, diffs, file contents, author emails,
  assistant replies, tool output and token counts.
- A run with local stats only never replaces a saved report that has Landmark
  results. It goes to `report-<year>-local.json`, which you can open with
  `wrapped --replay <file>`. A new Landmark run does replace the saved report.
- `~/.mac-wrapped/` holds reports, which include the sent text, and the agent
  cache. Delete it to remove them.

## Layout

```
bin/wrapped              CLI launcher
install.sh               installer for curl
scripts/install.sh       install a local build
scripts/release.sh       build, sign and package a release into dist/
packaging/homebrew/      the Homebrew formula, filled in for each release
app/                     AXTUI front end (C++20)
  credentials.cpp          hidden prompt and Keychain storage
  main.cpp                 flags, screens, headless --shot / --flow
  screens.cpp              setup, scan, preview, the Landmark step
  slides.cpp               the Wrapped slides and the source inspector
  type.cpp                 display type, palettes, animated spectral backgrounds and metallic ornaments
  report.cpp               JSON report model, engine subprocess
src/                     data engine (Node, no dependencies)
  engine.js                JSON protocol: scan / extract / local
  sources/                 git, agent sessions, shell, notes
  stats.js                 deterministic local stats
  payload.js redact.js     what's sent: selection, secret filter, chunking
  landmark.js report.js    Landmark adapter; mapping spans back to sources
  sample.js                labeled sample data
```

## Known limitations

- It needs a kitty-graphics terminal or AXTUI Desktop.
- Agent stats cover Claude Code and Codex session formats as of December 2026.
  Other exports are read as simple message arrays.
- Token counts are output tokens per session. A session that crosses into the
  year counts in full.
- The secret filter is best-effort.
- The Landmark API is labeled preview, so its formats may change.
