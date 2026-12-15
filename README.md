# HodeIA

**Your personal research assistant — powered by AI.**

HodeIA helps you manage, summarize, and search through your collection of academic papers. Import PDFs, get AI-generated structured summaries, pull their reference lists, and ask questions across your entire library.

A **free, open-source and local alternative** to ChatPDF, SciSpace, NotebookLM or Scholarcy for your own papers, and to Elicit or Consensus when your questions are about the papers you already have. With a local model, the text of your papers never leaves your computer. See [HodeIA as an alternative](#hodeia-as-an-alternative).

[![License: AGPL-3.0](https://img.shields.io/badge/License-AGPL--3.0-blue.svg)](https://opensource.org/licenses/AGPL-3.0)
[![C++23](https://img.shields.io/badge/C++-23-blue.svg)]
[![Platform: Linux · Windows](https://img.shields.io/badge/Platform-Linux%20%C2%B7%20Windows-green.svg)]
[![Listed on mcpservers.org](https://mcpservers.org/badge.svg)](https://mcpservers.org/servers/hancito/hodeia)

> _"HodeIA" — from the Ancient Greek ὁδός (hodós), meaning "path." A fitting name for a tool that guides you through your library and answers your questions._

---

## Features

- **Local AI first**: HodeIA is built around a local-AI-first strategy, a performance-focused stack (C++, llama.cpp, Qt, SQLite) keeps it fast and lightweight. If you prefer, you can also point it at a model server (Ollama, LM Studio, or any OpenAI- or Anthropic-compatible API) for faster inference.
- **Import PDF papers**: Add individual files or whole folders. HodeIA extracts the text automatically, and falls back to OCR for scanned documents and for unreadable text layers. Formulas the OCR cannot read are marked `[formula]`, and the models are shown the page image instead.
- **Zotero**: Follow Zotero collections in a project; HodeIA proposes their new PDFs and imports the ones you pick. It only reads Zotero, never writes to it.
- **Summarize your papers**: Get a structured summary per paper — title, authors, journal, year, topics, research objective, methodology, key findings, limitations, and a citable abstract.
- **References & citations**: After a paper is summarized, HodeIA pulls the works it cites and the works that cite it from [OpenAlex](https://openalex.org), formatted as APA-style bibliographies.
- **Ask questions across your library**: Query all your papers in plain language and get a synthesized, academic-style answer with inline citations. The more papers you add, the better the answers.
- **Agent mode**: Converse with a coding agent you installed yourself (Claude Code, Codex, Antigravity, Qwen Code or Hermes Agent). It searches your library through HodeIA's tools, answers with citations, can search the web for papers you do not have yet, and is kept away from everything else (no commands, no file changes).
- **View papers visually**: Browse page-by-page thumbnails alongside the extracted text, the generated summary, and the references.
- **Export summaries**: Export any summary — or a whole batch of them — to PDF.
- **20+ themes**: Catppuccin, Dracula, Gruvbox, Nord, Monokai, GitHub, and more.
- **Answer language**: Summaries are written in the language you choose in **Settings → Answer Language** (English, French, Spanish, German, Italian or Portuguese); answers to a question follow the language it is asked in.
- **Localized UI**: English and French.

HodeIA organizes your research into **projects**. Each project is an isolated workspace with its own database and summaries, so you can keep a separate project per research topic, course, or grant.

Full architecture, pipeline detail, database schema, and per-platform build instructions live in [docs/TECHNICAL.md](docs/TECHNICAL.md).

---

## HodeIA as an alternative

HodeIA works on **your own library**: the PDFs you import or follow in Zotero. It is free, open source, and runs on your computer, with a local model or a server of your choice.

| If you use... | HodeIA can... |
| --- | --- |
| **Chat with PDF tools**: ChatPDF, AskYourPDF, ChatDOC, Humata, PDF.ai | Replace them: ask questions across one paper or the whole library, with citations |
| **Research PDF readers**: SciSpace, Anara, Paperguide, Scholarcy | Replace them for your own papers: structured summaries, questions, references and citing works |
| **NotebookLM** | Replace it for research papers, with summaries per paper and answers in an academic style |
| **Zotero AI plugins**: Beaver, llm-for-zotero, Zocrates, Zotero AI Reader | Replace them: HodeIA follows your Zotero collections, reads Zotero only and never writes to it |
| **Local RAG apps**: AnythingLLM, GPT4All LocalDocs, Kotaemon, PaperQA2 | Replace them for papers: OCR and formulas, summaries, references from OpenAlex, MCP tools for agents |
| **Elicit, Consensus, Undermind** | Complement them: these search hundreds of millions of papers; HodeIA answers from the papers you have, and its agent mode can search the web for the ones you lack |
| **Connected Papers, ResearchRabbit, Litmaps** | Partly: HodeIA lists each paper's references and the works that cite it, without a citation graph |

Names are trademarks of their owners. HodeIA is not affiliated with any of them.

---

## Tech Stack

HodeIA prioritizes performance, so it is built on a fast, low-memory native stack written in C++. It runs models directly with [llama.cpp](https://github.com/ggml-org/llama.cpp) (no server), parses PDFs with MuPDF, and stores everything in a local SQLite database. It automatically uses your best available hardware (GPU or CPU).

For the full component-by-component breakdown, see [docs/TECHNICAL.md](docs/TECHNICAL.md).

---

## Supported Backends

HodeIA can run models **locally** or against a **remote** endpoint — and you can mix both.

| Backend               | Description                                                     |
| --------------------- | --------------------------------------------------------------- |
| **Local (llama.cpp)** | Run GGUF models directly on your GPU (CUDA / Vulkan) or CPU     |
| **Remote API**        | Connect to Ollama, LM Studio, or any OpenAI- or Anthropic-compatible endpoint, with your API key if needed |
| **Agent**             | A coding agent installed on your computer, with your own login (see [Agent mode](#agent-mode)) |

Everything is managed in the **Models** menu: add a GGUF model you downloaded with **Models → Add Local Model...**, or add a remote endpoint or an agent in **Models → Manage Backends...** (name, API, URL or agent, optional API key, then **Check Connection**), then select it in **Models → Backend**. The model in use is picked in the **Active Model** list of the toolbar.

### Getting models

At startup, when no local model is available and no other backend is in use, HodeIA offers to download a small **Qwen3.5-0.8B** model at _Q4_, with its MMPROJ file for images (766 MB in all). The download runs in the background, can be paused, and is resumed if it was interrupted; **Models → Download the Default Model...** starts it at any time. For larger models, download a GGUF file (plus its optional MMPROJ file for image support) and add it with **Models → Add Local Model...** — any GGUF works. A good source is [Hugging Face](https://huggingface.co), where [Unsloth](https://huggingface.co/unsloth) publishes GGUF versions of the [Qwen3.5](https://huggingface.co/collections/unsloth/qwen35) and [Gemma4](https://huggingface.co/collections/unsloth/gemma-4) families.

**Recommended models** (Q4_K_XL quantization — the best quality-to-size balance). Pick the largest model your memory can hold; VRAM needs are for the model weights plus a small context. These models were tested and known to works fine with HodeIA.

| Model                                                                      | Size (Q4) | Min VRAM / RAM | Best for                                               |
| -------------------------------------------------------------------------- | --------- | -------------- | ------------------------------------------------------ |
| [Qwen3.5-2B](https://huggingface.co/unsloth/Qwen3.5-2B-GGUF/tree/main)     | ~1.4 GB   | ~6 GB          | For modest hardware runs fine on integrated GPU        |
| [Gemma4-2B](https://huggingface.co/unsloth/gemma-4-E2B-it-GGUF/tree/main)  | ~3 GB     | ~6 GB          | Better than the 0.8B model runs fine on integrated GPU |
| [Qwen3.5-4B](https://huggingface.co/unsloth/Qwen3.5-4B-GGUF/tree/main)     | ~2.5 GB   | ~6 GB          | Everyday summaries, better quality                     |
| [Gemma4-4B](https://huggingface.co/unsloth/gemma-4-E4B-it-GGUF/tree/main)  | ~6 GB     | ~8 GB          | Strong all-round reasoning                             |
| [Qwen3.5-9B](https://huggingface.co/unsloth/Qwen3.5-9B-GGUF/tree/main)     | ~5 GB     | ~8 GB          | High-quality summaries, dedicated GPU                  |
| [Gemma4-12B](https://huggingface.co/unsloth/gemma-4-12b-it-GGUF/tree/main) | ~7 GB     | ~12 GB         | Best quality, 12 GB+ VRAM                              |

> **Higher quantization = better quality, more memory.** Q4 is the sweet spot; if you have extra VRAM, Q5/Q6/Q8 of the same model will be more accurate. A CPU-only machine can run the 2B/4B models (slower). When in doubt, start with the default 0.8B model and step up as your hardware allows.

### Agent mode

In agent mode, a coding agent installed on your computer converses with you: it searches your library itself, reads the summaries and pages it needs, answers with citations and suggests ways to take the research further. HodeIA does not ship the agent: you install it and log in with your own account, then HodeIA connects to it directly (no adapter, no API key in HodeIA).

| Agent        | Install (Linux / macOS · Windows PowerShell)                                                                 | Log in                  |
| ------------ | ------------------------------------------------------------------------------------------------------------ | ----------------------- |
| Claude Code  | `curl -fsSL https://claude.ai/install.sh \| bash` · `irm https://claude.ai/install.ps1 \| iex`               | `claude`                |
| Codex        | `curl -fsSL https://chatgpt.com/codex/install.sh \| sh` · `powershell -ExecutionPolicy ByPass -c "irm https://chatgpt.com/codex/install.ps1 \| iex"` | `codex login`           |
| Antigravity  | `curl -fsSL https://antigravity.google/cli/install.sh \| bash` · `irm https://antigravity.google/cli/install.ps1 \| iex` | `agy`, then sign in |
| Qwen Code    | `curl -fsSL https://qwen-code-assets.oss-cn-hangzhou.aliyuncs.com/installation/install-qwen-standalone.sh \| bash` · `irm https://qwen-code-assets.oss-cn-hangzhou.aliyuncs.com/installation/install-qwen-standalone.ps1 \| iex` | `qwen`, then `/auth` |
| Hermes Agent | `curl -fsSL https://hermes-agent.nousresearch.com/install.sh \| bash` · `iex (irm https://hermes-agent.nousresearch.com/install.ps1)` | `hermes setup` |

The standalone installers need no Node.js (the agents that use it bring their own). On Windows, run the PowerShell command with `powershell -ExecutionPolicy ByPass -c "..."` if scripts are blocked.

**If HodeIA does not find the agent**, add the agent's folder to the PATH. On Linux every agent above installs into `~/.local/bin`, but an app started from the desktop menu does not read `~/.bashrc`: run `echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.profile`, then log out and back in. On Windows, run in PowerShell (here for Claude Code), then reopen **Manage Backends**:

```powershell
[Environment]::SetEnvironmentVariable("Path", [Environment]::GetEnvironmentVariable("Path", "User") + ";$env:USERPROFILE\.local\bin", "User")
```

The Windows folders: Claude Code `$env:USERPROFILE\.local\bin`, Codex `$env:LOCALAPPDATA\Programs\OpenAI\Codex\bin`, Antigravity `$env:LOCALAPPDATA\agy\bin`, Qwen Code `$env:LOCALAPPDATA\qwen-code\bin`, Hermes Agent `$env:LOCALAPPDATA\hermes\bin`.

1. Install the **command-line version** of the agent, even if you already use its app (Claude Desktop, the Codex app, the Antigravity IDE...): HodeIA starts the agent's command (`claude`, `codex`, `agy`, `qwen`, `hermes`), which the apps usually do not install. Log in and check that it answers in a terminal.
2. **Models → Manage Backends...**: choose the *Agent* API and your agent, leave the command empty (unless the agent is outside the PATH), **Check Connection**, **Add Backend**.
3. Select the backend in **Models → Backend** and a model in **Active Model** (*default* lets the agent choose).
4. Open **Query your library**, turn on **Agent mode**, click **New Conversation**. Conversations are kept in the project and resume where you left them.

**What the agent can do.** It uses HodeIA's library tools (search, list of papers, summaries, pages and their images, citations, saving a summary, your other projects when you ask for them) and can search the web, for instance to find papers that are not in your library. HodeIA forbids everything else (shell commands, changing or deleting files), even when the agent's own settings allow it elsewhere. For Hermes Agent, HodeIA creates a `hodeia` Hermes profile limited to the web for this. Your questions, the agent's web searches and the passages it reads go to the agent's provider, under the terms of your account; an agent such as Qwen Code or Hermes Agent set up with a local model keeps everything on your machine.

**Project memory.** Each project keeps notes for the agents: its subject, its audience, your decisions and preferences. When you state something lasting, the agent proposes a note and HodeIA asks you to save it (you may reword it first). When you explicitly ask it to remember something, the agent saves the note at once and HodeIA shows it to you, to keep or remove. Every new conversation starts with these notes. **Project → Project Memory...** shows and edits them; they are a Markdown file, `memory.md`, in the project's folder. Clearing a project keeps its memory.

**HodeIA as an MCP server.** The same library tools are available to any MCP client (Claude Desktop, an editor...): register the command `Hodeia --mcp` (stdio). It serves the project open in HodeIA, or another project when the agent names it, and the project memory too.

### Optional: OpenAlex API key

Citations are pulled from OpenAlex, which is free without a key. You can optionally set an API key in **Settings → OpenAlex API Key...** to raise rate limits.

---

## Download

The easiest way to get started is to grab a precompiled build from the [GitHub Releases](https://github.com/hancito/Hodeia/releases) page — no build tools required. Pick the archive for your platform:

| Platform              | Asset                | How to install                                |
| --------------------- | -------------------- | --------------------------------------------- |
| Debian, Ubuntu, Mint  | `hodeia_*.ubuntu24.04_amd64.deb` | `sudo apt install ./hodeia_*.deb` (Ubuntu 24.04+, Debian 13+, Mint 22+; a `.ubuntu26.04` build is there for Ubuntu 26.04) |
| Fedora                | `hodeia-*.x86_64.rpm` | `sudo dnf install ./hodeia-*.rpm`            |
| Linux (Arch)          | `PKGBUILD`           | Use the PKGBUILD or an aur helper             |
| Windows               | `Hodeia-*-x64.exe`   | Run the installer                             |

On Linux, NVIDIA GPU owners also install the matching `hodeia-cuda` package (CUDA backend, with the CUDA runtime; the NVIDIA driver must be installed). Without it, HodeIA uses Vulkan or the CPU. The Windows installer includes CUDA, and a copy it installed downloads and installs the next versions itself; on Linux, HodeIA points to the new release.

After installing, launch **HodeIA** from your applications menu. The app sets up its data folder on first run and offers to download a small chat model (an Internet connection is needed for that) — see [Getting models](#getting-models) to pick another one.

> Want to compile from source instead? See [Building from Source](#building-from-source).

---

## Building from Source

> **Just want to use HodeIA?** Skip to [Projects & Data Layout](#projects--data-layout) — you don't need to build anything. The rest of this section is for developers who want to compile from source.

HodeIA is a C++/Qt application with a modular build: a top-level `CMakeLists.txt` detects your platform and routes to `cmake/Platform<OS>.cmake`, which sets up the third-party libraries, GPU-backend discovery, and post-build deployment.

### Prerequisites (all platforms)

- **CMake** ≥ 3.25
- **Qt 6** ≥ 6.10 (Quick, QuickControls2, Concurrent, Network)
- **C++23-compatible compiler** — Clang/LLVM (Linux / macOS) or MSVC (Windows)
- **Ninja** (Linux / macOS / Windows)
- **vcpkg** (Windows only) — provides MuPDF, Tesseract, Leptonica, and the Vulkan loader

`deps/` fetches the third-party libraries at the versions pinned in `deps/versions.cmake` and builds them into `build/deps/` (not tracked by git):

- **Linux / macOS** — llama.cpp, MuPDF, Tesseract, Leptonica, SQLite and sqlite-vec, all from source.
- **Windows** — llama.cpp, SQLite and sqlite-vec from source; MuPDF, Tesseract, Leptonica and the Vulkan loader through vcpkg.

### Building

| Platform | Commands (from the repo root)                                                        |
| -------- | ------------------------------------------------------------------------------------ |
| Linux    | `scripts/hodeia.sh deps`, then `scripts/hodeia.sh build Release`                     |
| Windows  | `scripts\hodeia.ps1 deps`, then `scripts\hodeia.ps1 build Release`                   |
| macOS    | Same as Linux. **Not yet available**: experimental and untested.                     |

> `hodeia.sh help` lists every command and option. The app is built into `build/<configuration>/`.
> `hodeia.sh package --format deb|rpm` / `hodeia.ps1 package` build the packages / the Windows installer into `build/dist/`. On Arch, `package/arch/PKGBUILD` builds everything from source with `makepkg -s`. See [docs/PACKAGING.md](docs/PACKAGING.md).

### GPU backend selection

At runtime HodeIA automatically picks the best available backend (CUDA, then Vulkan, then CPU) — no configuration needed. NVIDIA GPUs older than Turing (Maxwell, Pascal, Volta), which CUDA 13 no longer supports, are used through Vulkan.

---

## Platform Support

| Platform              | Status                   | Notes                                                                                                                                                         |
| --------------------- | ------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Linux                 | ✅ Supported             | Static libs + llama.cpp `.so`; GPU auto-detect                                                                                                                |
| Windows (MSVC)        | ✅ Supported             | Native MSVC + vcpkg; CPU/Vulkan/CUDA, runtime auto-detect                                                                                                     |
| macOS (Apple Silicon) | 🚧 **Not yet available** | Experimental & untested — the app is not yet released for macOS. Metal backend; the CMake build mirrors the (tested) Linux schema but has not been validated. |

---

## Projects & Data Layout

HodeIA keeps everything in one data folder, organized by **project**. Each project is an isolated workspace with its own summaries and records — create as many as you like (one per research topic, course, or grant). Your PDFs are only read at import: HodeIA stores their text and an image of each page, never the PDF itself, so your files are never moved, copied or modified.

```
~/.local/share/Hodeia/
├── config.json          # your settings: theme, models, language, etc.
├── Projects/
│   └── <project_name>/
│       ├── <project_name>.db   # the project's data (summaries, conversations, Zotero, etc.)
│       └── IMG/                # page images (PNG)
├── Models/
│   ├── Summarizers/           # chat models you use (GGUF files)
│   ├── Downloads/             # the default model while it is downloaded
│   └── Embedders/             # the embedding model (bundled)
├── Agent/                     # the agents' working folder (agent mode)
└── Agents/
    ├── profiles/              # optional: your own agent profiles (JSON)
    └── state/                 # files HodeIA writes for the agents (settings, hooks)
```

> On Windows the data folder is `%APPDATA%\Hodeia` instead. Uninstalling HodeIA never touches it.

See [docs/TECHNICAL.md](docs/TECHNICAL.md#configuration) for the full configuration schema.

---

## Contributing

Contributions are welcome. A few pointers:

- Follow the existing style: **C++23**, Qt Quick for UI, modular CMake.
- Third-party libs go through `deps/` (never vendor into `src/` or `include/`).
- Platform-specific build logic belongs in `cmake/Platform<OS>.cmake`.
- New features should keep the three-pipeline structure (ingestion / summarization / RAG) intact.
- Build on your platform before submitting — the build auto-parallelizes across cores.

See [docs/TECHNICAL.md](docs/TECHNICAL.md) for the architecture, pipeline details, and database schema.

---

## License

**GNU Affero General Public License v3.0** — see [LICENSE](LICENSE).

HodeIA is free and open source. You are free to use, modify, and share it under the terms of the AGPL-3.0.

HodeIA is built with **Qt** (LGPL 3.0) and includes other third-party open-source components. The required citation, acknowledgments, and licensing notices for those are in [NOTICE](NOTICE).

---

## Links

- **Technical documentation** — [docs/TECHNICAL.md](docs/TECHNICAL.md)
- **Packaging** — [docs/PACKAGING.md](docs/PACKAGING.md)
- **OpenAlex** — [https://openalex.org](https://openalex.org) (citation data source)
- **llama.cpp** — [https://github.com/ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp)
- **MuPDF** — [https://mupdf.com](https://mupdf.com)
- **Tesseract** — [https://github.com/tesseract-ocr/tesseract](https://github.com/tesseract-ocr/tesseract)
- **sqlite-vec** — [https://github.com/asg017/sqlite-vec](https://github.com/asg017/sqlite-vec)
