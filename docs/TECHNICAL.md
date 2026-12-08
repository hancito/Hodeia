# Hodeia — Technical Documentation

This document covers the architecture, code layout, core pipelines, database schema, configuration, and the full per-platform build (Linux / macOS / Windows). It is the single technical reference — build requirements are included here, not in a separate file.

---

## Architecture

Hodeia is a C++/Qt 6 Quick application. The layers, top to bottom:

```
┌─────────────────────────────────────────────────────────┐
│                   QML UI Layer                          │
│  Main.qml │ RagWindow.qml │ DisplayPane │ SummaryDbPane │
│  RagDbPane │ QueryPane │ MyMenuBar │ MyToolBar          │
│  BackendWindow │ Colors.qml │ Fonts.qml                  │
├─────────────────────────────────────────────────────────┤
│              C++ Controllers (QQML-invokeable)          │
│  EngineController │ SummaryController │ QueryController  │
│  AgentChatController │ ConfigManager │ ThemeManager     │
│  Helpers                                                │
│  OpenAlexClient │ CitationsModel                          │
├─────────────────────────────────────────────────────────┤
│                  Worker Threads                         │
│  IngestionEngine │ Summarizer │ QueryWorker             │
│  (QtConcurrent + QThread, one worker per controller)    │
├─────────────────────────────────────────────────────────┤
│                 Backend Layer                           │
│  LocalBackend (llama.cpp libcommon, llama.h)            │
│  RemoteBackend (QNetworkAccessManager / OpenAI HTTP)    │
│  AnthropicApi │ AgentBackend (agent connectors,         │
│  src/agents: Claude │ Codex │ ACP, one process each)    │
├─────────────────────────────────────────────────────────┤
│                 Extraction Layer                        │
│  MuPDF (structured text + page rendering)               │
│  Tesseract + Leptonica (OCR fallback)                   │
├─────────────────────────────────────────────────────────┤
│                   Data Layer                            │
│  SQLite3 (embedded, WAL) │ sqlite-vec (vec0 virtual     │
│  table) │ SummaryModel │ QueryModel │ CitationsModel    │
└─────────────────────────────────────────────────────────┘
```

The three worker pipelines run off the GUI thread:

- **Ingestion** — `EngineController` owns an `IngestionEngine` worker on a `QThread`; `QtConcurrent` parallelizes per-file hashing/extraction.
- **Summarization** — `SummaryController` owns a `Summarizer` worker; it loads/unloads models around the LLM call.
- **RAG query** — `QueryController` owns a `QueryWorker`; each query runs on its own thread.

The agent mode (see [Agents & MCP](#agents--mcp)) runs no worker thread: `AgentChatController` drives an agent process asynchronously from the GUI thread, and the agent reaches the library through a second HodeIA process, `Hodeia --mcp`.

`main.cpp` constructs the singletons, registers them on the QML context, and loads the `Hodeia` QML module. It also sets up crash/diagnostic logging, console mirroring, llama.cpp log capture, font registration, and translation loading (see [Logging & Diagnostics](#logging--diagnostics)).

---

## Tech Stack

| Component           | Technology                                              |
| ------------------- | ------------------------------------------------------- |
| UI Framework        | Qt 6.10+ (Qt Quick / QML, QuickControls2, Fusion style) |
| Language            | C++23                                                   |
| Build System        | CMake 3.25+ (Ninja on all platforms)                    |
| Local LLM Inference | llama.cpp (GGUF models, `llama.h` + `libcommon`)        |
| Multimodal          | mtmd (llama.cpp) with mmproj projectors                 |
| Remote LLM          | OpenAI-compatible REST API                              |
| PDF Parsing         | MuPDF (layout-aware structured text + page rendering)   |
| OCR                 | Tesseract + Leptonica (LSTM-only, legacy engine off)    |
| Database            | SQLite3 (embedded, WAL mode)                            |
| Vector Search       | sqlite-vec (`vec0` virtual table)                       |
| Embedding Model     | multilingual-e5-small (384 dims, via llama.cpp)         |
| Citations           | OpenAlex REST API (works search, `cites` / `cited_by`)  |
| GPU Backends        | CUDA, Vulkan, CPU (auto-detected) / Metal (macOS)       |
| Threading           | Qt Concurrent, QThread, QThreadPool                     |

---

## Project Structure

```
Hodeia/
├── CMakeLists.txt                  # Slim build entry: project, Qt, platform routing
├── NOTICE                          # Qt + third-party licensing notices
├── LICENSE                         # AGPL-3.0
├── README.md                       # User-facing README
├── docs/
│   ├── TECHNICAL.md               # This file
│   └── PACKAGING.md               # Packaging status + plan (Linux / Windows)
│
├── package/
│   ├── arch/                       # PKGBUILD + hodeia.desktop (installs to /opt/hodeia)
│   ├── arch-cuda/                  # PKGBUILD of hodeia-cuda (CUDA backend)
│   └── windows/hodeia.iss          # Inno Setup installer script
│
├── .github/                        # CI: linux-packages.yml, windows-package.yml, prepare-release
│
├── cmake/                          # Modular CMake scripts
│   ├── CompilerFlags.cmake         # C++23, warnings, optimisation, LTO (opt-in)
│   ├── PlatformLinux.cmake         # Static .a + system libs, GPU discovery, patchelf deploy
│   ├── PlatformWindows.cmake       # Native MSVC + vcpkg, llama import libs, windeployqt
│   ├── PlatformMac.cmake           # library map, Metal, macdeployqt
│   ├── PackagingLinux.cmake        # install() rules + CPack: hodeia / hodeia-cuda .deb and .rpm
│   └── RemoveOldLlama.cmake        # removes llama.cpp libraries left by an older build
│
├── deps/                           # Third-party libraries: fetched, built, staged into build/deps
│   ├── versions.cmake              #   the pinned versions (the only place)
│   ├── CMakeLists.txt              #   one target per dependency
│   ├── fetch.cmake  stage.cmake    #   pinned git checkout / copy into build/deps/install
│   ├── sqlitevec/                  #   vec0 build
│   └── vcpkg/                      #   Windows: manifest, overlay ports (MuPDF, gumbo, Tesseract)
│
├── scripts/
│   ├── hodeia.sh  hodeia.ps1       # Launchers: deps, build, package, clean
│   ├── hodeia.cmake                #   the commands themselves
│   └── Windows/package-app.ps1     #   Inno Setup installer → build/dist/
│
├── include/                        # C++ headers, one per source file of src/ (flat, isolated from build/deps)
│
├── src/                            # C++ source files + target definitions
│   ├── CMakeLists.txt              # add_library(HodeiaEngine) + qt_add_executable(Hodeia)
│   ├── main.cpp                    # Entry point: logging, fonts, QML engine + registration
│   ├── configmanager.cpp           # JSON config, project CRUD, model/backend selection
│   ├── database.cpp                # SQLite DB init, table/schema creation, project switch
│   ├── sqlitedb.cpp                # SQLite wrapper (open, exec, prepare, transactions)
│   ├── projectstore.cpp            # Project database: versioned schema, migrations, backup before migrating
│   ├── libraryrepository.cpp  citationrepository.cpp
│   │                               # SQL of the papers / citations (all project SQL goes through repositories)
│   ├── reindexer.cpp  reindexcontroller.cpp
│   │                               # Background re-embedding recorded by a migration (Maintenance table)
│   ├── apppaths.cpp                # Where HodeIA keeps its files (data, models, agents)
│   ├── sqlitevec.cpp               # Vector embeddings (E5 via llama.cpp), vec0 CRUD/search
│   ├── ingestionengine.cpp         # PDF extraction (MuPDF + Tesseract), chunking
│   ├── ingestionpipeline.cpp  pdfextractor.cpp  mupdfcontext.cpp
│   │                               # Import steps, text of a PDF (MuPDF / OCR), MuPDF context with locks
│   ├── enginemanager.cpp           # Thread controller for the PDF ingestion pipeline
│   ├── localbackend.cpp            # Local llama.cpp backend (model loading, inference, mmproj)
│   ├── vramfit.cpp                 # GPU memory fitting: model probe, per-layer KV estimate, fit loop
│   ├── localprompt.cpp             # PromptPayload / PageImage, prompt assembly shared by probe and inference
│   ├── inferenceengine.cpp         # Token-level inference (text + multimodal)
│   ├── remotebackend.cpp           # HTTP client for OpenAI-compatible APIs
│   ├── anthropicapi.cpp            # Anthropic Messages API: requests and responses
│   ├── chatbackend.cpp             # The backend and model a generation would use
│   ├── cudadevices.cpp             # Hides from CUDA the NVIDIA GPUs older than Turing (NVML)
│   ├── systemmemory.cpp            # The machine's memory, to size parallel work
│   ├── prompts.cpp                 # Every text sent to a model (summary, query, agent)
│   ├── summarypromptbuilder.cpp  querypromptbuilder.cpp
│   │                               # The prompt of a summary / of a query
│   ├── retriever.cpp               # Semantic search: the chunks nearest to a question
│   ├── citationformat.cpp  metadataresolver.cpp
│   │                               # Citations in a query answer; author-year labels
│   ├── summarizer.cpp              # Paper summarization orchestrator
│   ├── summarythreadmanager.cpp    # Thread controller for summarization
│   ├── summary.cpp                 # SummaryModel (QAbstractListModel → QML)
│   ├── summaryproxymodel.cpp       # Sort/filter proxy for summaries
│   ├── queryworker.cpp             # RAG query execution worker
│   ├── querycontroller.cpp         # Thread controller for RAG queries
│   ├── query.cpp                   # QueryModel (QAbstractListModel → QML)
│   ├── queryproxymodel.cpp         # Sort/filter proxy for queries
│   ├── citationsmodel.cpp          # CitationsModel over the Citations table (APA format)
│   ├── openalex.cpp                # OpenAlexClient: references / citing works
│   ├── thememanager.cpp            # JSON-based theme loading
│   ├── helpers.cpp                 # QML helpers: summary display / PDF export, local models, remote backend models
│   ├── filedownloader.cpp          # One verified file download (size + SHA-256, .part, resume)
│   ├── modelcatalog.cpp            # The downloadable model: URLs, sizes, SHA-256
│   ├── modeldownloader.cpp         # Download + installation of the default model (QML `modelDownloader`)
│   ├── updatechecker.cpp           # New releases on GitHub (QML `updateChecker`)
│   ├── updateinstaller.cpp         # Windows: download + start of the new installer (QML `updateInstaller`)
│   ├── summaryformat.cpp           # PaperSummary: LLM JSON parsing (with repairs) and HTML rendering
│   ├── pdfexport.cpp               # HTML → PDF rendering with MuPDF (fz_story, footer, ToUnicode fix)
│   ├── textformat.cpp              # LLM output cleanup: LaTeX → Unicode, Markdown escaping
│   ├── conversationformat.cpp      # HTML of a conversation for the PDF export
│   ├── notifier.cpp                # Problems the user must hear about (status bar)
│   ├── logrotation.cpp             # Hodeia.log and the logs of the last five runs
│   ├── zoterolocator.cpp  zoterosqlitesource.cpp
│   │                               # Finding Zotero, reading a copy of zotero.sqlite
│   ├── zoterosync.cpp  zoterorepository.cpp  zoterocollectionmodel.cpp  zoterocontroller.cpp
│   │                               # Zotero connector: what to propose, its tables, QML `zoteroController`
│   ├── mcpserver.cpp  mcpstdio.cpp # MCP server (JSON-RPC over stdio) for `Hodeia --mcp`
│   ├── mcplibrary.cpp              # The MCP library tools (search, list, summary, page, page image, citations, save, projects, memory)
│   ├── projectmemory.cpp           # A project's memory.md: notes served to agents, their proposals
│   ├── projectmemorycontroller.cpp # Project memory for QML (`projectMemoryController`), file watcher
│   ├── agentchatcontroller.cpp     # Agent mode: conversations with an agent (QML `agentChat`)
│   ├── agentbackend.cpp            # "Agent" chat backend, agent profiles for QML, work folder
│   ├── conversationrepository.cpp  # SQL of the Conversations tables
│   ├── agents/                     # Agent connectors (no dependency on the rest of HodeIA)
│   │   ├── agentconnection.h       #   Connection / Connector interfaces, SessionOptions, Profile
│   │   ├── agentprocess.cpp        #   JSON-lines agent process, availability checks
│   │   ├── agentregistry.cpp       #   connectors + profiles (built-in and user)
│   │   ├── agentsync.cpp           #   openSync / promptSync for worker threads
│   │   ├── agentguard.cpp          #   tool guard for agent hooks (`Hodeia --agent-guard`)
│   │   ├── builtinconnectors.cpp.in#   generated list of the connector folders
│   │   ├── connectors/
│   │   │   ├── acp/                #   Agent Client Protocol (Qwen Code, Antigravity, Hermes)
│   │   │   ├── claude/             #   Claude Code stream-json CLI
│   │   │   └── codex/              #   `codex app-server` JSON-RPC
│   │   └── profiles/*.json         #   built-in agent profiles (resources :/agents/profiles)
│   └── hodeia.rc                   # Windows only: embeds the app icon in Hodeia.exe
│
├── ui/                             # QML files
│   ├── Main.qml                    # Main window (split view: paper list + detail)
│   ├── RagWindow.qml               # Query window (classic queries, agent mode); independent of the main window, follows its project
│   ├── DisplayPane.qml             # Paper detail: text / LaTeX / references / PDF tabs
│   ├── SummaryDbPane.qml           # Paper list with search, sort, select, summarize
│   ├── RagDbPane.qml               # Query history list
│   ├── QueryPane.qml               # Query input + response display
│   ├── MyMenuBar.qml               # File menu (projects), Settings (themes, backends, models)
│   ├── MyToolBar.qml               # Toolbar: import, model selector, query button
│   ├── BackendWindow.qml           # Dialog: add / edit / remove backends (OpenAI, Anthropic, Agent)
│   ├── ModelDownloadDialog.qml     # Default model: offer at startup, download progress
│   ├── ConversationListPane.qml    # Agent mode: list of conversations
│   ├── ConversationPane.qml        # Agent mode: messages, tool steps, input
│   ├── ZoteroWindow.qml            # Zotero: data folder, followed collections, new PDFs
│   ├── ProjectMemoryWindow.qml     # Project memory: edit the notes served to agents
│   ├── MemoryReviewWindow.qml      # Opens when an agent proposed or saved a memory note
│   ├── IngestionDialog.qml  StatusBar.qml  ThemedWindow.qml  MessageBox.qml
│   ├── Style.qml  Styled*.qml      # Shared look and the styled controls
│   ├── Colors.qml                  # Singleton: theme color properties
│   ├── Fonts.qml                   # Singleton: font family names
│   └── themes/                     # 28 JSON theme files
│
├── build/                          # Not tracked: deps/, Debug/, Release/..., dist/
│
├── Resources/                      # Icons, Tesseract data, bundled embedder model
│   ├── tessdata/eng.traineddata
│   └── Models/Embedders/multilingual-e5-small-q8_0.gguf
│
├── Fonts/                          # Custom application fonts
│   ├── EB_Garamond/                # PDF export (static/, read by MuPDF)
│   ├── Google_Sans/                # UI (variable font)
│   └── Google_Sans_Code/           # monospace (variable font)
│
└── translations/                   # Qt Linguist catalogs
    └── hodeia_fr.ts                # French (English is the source language)
```

> The CMake module URI is `Hodeia` — `engine.loadFromModule("Hodeia", "Main")` in `main.cpp`.

---

## Prerequisites

- **CMake** ≥ 3.25
- **Qt 6** ≥ 6.10 (Quick, QuickControls2, QuickEffects, Concurrent, Network, LinguistTools)
- **C++23-compatible compiler** (Clang 17+ on Linux/macOS, MSVC via Visual Studio on Windows)
- **Ninja** (Linux / macOS / Windows)
- **patchelf** (Linux, for RPATH manipulation)
- **OpenMP** (ggml CPU parallelism — `libomp` on macOS)
- **vcpkg** (Windows only)

The third-party development libraries (MuPDF, Tesseract, Leptonica, llama.cpp, sqlite-vec) are fetched and built by `deps/` (through vcpkg for some of them on Windows) — see [Building from source](#building-from-source) for each.

---

## Building from Source

The top-level `CMakeLists.txt` detects the platform and includes the matching `cmake/Platform<OS>.cmake`, which sets up third-party linking, GPU-backend discovery, and `POST_BUILD` deployment. Target definitions live in `src/CMakeLists.txt` (the `HodeiaEngine` static library + the `Hodeia` executable).

### Linux

Install the system packages for your distribution, build the dependencies (once), then the app.

#### System packages

**Arch / Manjaro**

```bash
sudo pacman -S clang cmake ninja qt6-base qt6-declarative patchelf pkgconf \
  qt6-tools qt6-shadertools vulkan-icd-loader vulkan-headers shaderc spirv-headers \
  libpng libjpeg-turbo libtiff zlib openmp make git
```

**Debian / Ubuntu**

```bash
sudo apt install -y clang cmake ninja-build patchelf pkg-config git make \
  libpng-dev libjpeg-dev libtiff-dev zlib1g-dev libvulkan-dev glslc spirv-headers \
  libclang-rt-dev libomp-dev qt6-base-dev qt6-declarative-dev libvulkan1
```

**Fedora**

```bash
sudo dnf install clang cmake ninja qt6-qtbase qt6-qtquickcontrols2 \
  patchelf pkgconf-pkg-config libomp-devel git make \
  libpng-devel libjpeg-turbo-devel libtiff-devel zlib-devel \
  vulkan-loader-devel vulkan-headers glslc spirv-headers-devel
```

#### Third-party libraries

```bash
scripts/hodeia.sh deps                              # everything, into build/deps
scripts/hodeia.sh deps mupdf                        # one dependency
scripts/hodeia.sh deps --backends cpu,vulkan,cuda   # fail if a backend cannot be built
scripts/hodeia.sh deps --source-dir llama=~/llama.cpp   # a local source tree
```

Only what changed is rebuilt. By default (`--backends auto`) the llama.cpp GPU backends this machine can build are built: Vulkan needs `glslc` and the headers, CUDA needs `nvcc`.

**Updating a dependency:** change its tag and commit in `deps/versions.cmake` (for SQLite: version, year of the download URL and SHA3-256), then run `hodeia.sh deps`. MuPDF and Tesseract also have their version in `deps/vcpkg/ports/{libmupdf,gumbo,tesseract}/vcpkg.json`, and the Arch `PKGBUILD`s repeat the versions (`prepare()` checks them).

#### Build

```bash
scripts/hodeia.sh build            # Debug (with the unit tests)
scripts/hodeia.sh build Release    # LTO
```

> CMake auto-detects the available GPU backend (CUDA > Vulkan > CPU). Force one with
> `-DLLAMA_FORCE_BACKEND=cpu|cuda|vulkan`. The forced value only sets the
> `HODEIA_BACKEND_*` compile definition — the actual backend is chosen at runtime by
> `ggml_backend_load_all()` from whichever `.so` are present.

> **Tests:** built by default in Debug only (`-DHODEIA_BUILD_TESTS=ON` for another configuration); run them with `ctest --test-dir build/Debug --output-on-failure`. Tests that need the bundled E5 model skip when its Git LFS object is missing; `tst_localsummary` runs a real summary only when `HODEIA_SUMMARY_MODEL` names a GGUF. On Windows, tests that load a model crash in Debug (the app's debug C runtime differs from the llama.cpp DLLs'): use RelWithDebInfo with `HODEIA_BUILD_TESTS=ON`.

> **Sanitizer builds (GCC/Clang):** add `-DHODEIA_SANITIZE=address,undefined` (ASan + UBSan) or
> `-DHODEIA_SANITIZE=thread` (TSan; it cannot be combined with `address`). The prebuilt MuPDF uses
> 4-byte struct alignment on x86-64, so UBSan's alignment check is turned off for
> `ingestionengine.cpp` only. The Zed tasks `Linux: Build & Run (Sanitize)` and `Linux: Run (Sanitize, leaks)` set this up.

### macOS (Apple Silicon)

> **⚠️ macOS is not yet available.** Support is **experimental and untested** — the app is not yet released for macOS. The CMake build below mirrors the (tested) Linux schema, but it has not been validated on a real Apple-Silicon host. Treat these steps as reference, not a supported build path.

Metal is the only GPU backend. Like Linux, llama.cpp is built **once, combined** (CPU + Metal); the app links the core libs only and selects the CPU microarch + Metal at runtime via `ggml_backend_load_all()`.

```bash
xcode-select --install
brew install cmake ninja llvm libomp libpng jpeg-turbo libtiff    # Qt 6.10+: Qt installer, or brew install qt
scripts/hodeia.sh deps
scripts/hodeia.sh build Release
```

Homebrew's LLVM is used when it is installed. The modules (CPU variants, Metal, `vec0`) are `.so` files on macOS too. CMake runs **`macdeployqt`** in `POST_BUILD`, which copies the Qt frameworks and plugins into `Hodeia.app`.

### Windows (MSVC + Ninja + vcpkg)

Native **MSVC** build — MSVC is the compiler, **Ninja** is the build generator (same as Linux/macOS). All native dependencies are MSVC-ABI (no MinGW/MSYS2). llama.cpp, SQLite and sqlite-vec are built from source; MuPDF, Tesseract, Leptonica, and the Vulkan loader come from **vcpkg** (triplet `x64-windows`). `scripts\hodeia.ps1` drives everything.

#### Prerequisites

| Component     | Version / choice                                                        | Install                                                                      |
| ------------- | ----------------------------------------------------------------------- | ---------------------------------------------------------------------------- |
| Visual Studio | recent, with "Desktop development with C++" + "C++ CMake tools" (Ninja) | [Visual Studio](https://visualstudio.microsoft.com/)                         |
| CMake         | ≥ 3.25                                                                  | bundled with VS, or `winget install Kitware.CMake`                           |
| Ninja         | latest                                                                  | bundled with VS "C++ CMake tools", or `winget install Ninja-build.Ninja`     |
| Qt 6          | ≥ 6.10, **MSVC 64-bit** build                                           | [Qt installer](https://www.qt.io/download) (pick the MSVC 64-bit kit)        |
| vcpkg         | latest                                                                  | `git clone https://github.com/microsoft/vcpkg C:\vcpkg`, then `bootstrap-vcpkg` |
| Vulkan SDK    | optional (Vulkan backend)                                               | [LunarG](https://vulkan.lunarg.com/)                                         |
| CUDA toolkit  | optional (CUDA backend)                                                 | [NVIDIA](https://developer.nvidia.com/cuda-downloads)                        |

#### vcpkg packages

Declared in `deps/vcpkg/vcpkg.json` (manifest mode):

| vcpkg port                         | Linked target                    | Linkage (Win) | Role                                                   |
| ---------------------------------- | -------------------------------- | ------------- | ------------------------------------------------------ |
| `libmupdf`                         | `unofficial::libmupdf::libmupdf` | **static**    | PDF (embeds freetype, harfbuzz, jbig2dec, openjpeg, …) |
| `tesseract` (overlay port)         | `Tesseract::libtesseract`        | dynamic       | OCR, built from the version of `deps/versions.cmake`   |
| `leptonica` (via tesseract)        | `leptonica`                      | dynamic       | images for OCR                                         |
| `vulkan-loader` + `vulkan-headers` | `Vulkan::Vulkan`                 | dynamic       | loader + `vulkan-1.dll`                                |

> The MuPDF port is named **`libmupdf`** (not `mupdf`). On Windows it builds **static** (incomplete DLL exports), so there is **no MuPDF DLL** to ship — the image codecs are embedded. The overlay port (`deps/vcpkg/ports/`) builds MuPDF from the checkout in `build/deps/src/mupdf` instead of the stock port's pinned version.

#### Dependencies

```powershell
powershell -ExecutionPolicy Bypass -File scripts\hodeia.ps1 deps
```

It finds Visual Studio (`vswhere`), vcpkg (`C:\vcpkg`, else `VCPKG_ROOT`, or `--vcpkg`), the Vulkan SDK and CUDA (the newest toolkit installed; a `VULKAN_SDK` or `CUDA_PATH` whose folder is gone is ignored), then builds llama.cpp (CPU + Vulkan + CUDA, one combined build, without OpenSSL: the installer could not ship it) and sqlite-vec into `build\deps\install`, and installs the vcpkg packages into `build\deps\vcpkg\installed`. If a path is too long, pass a short `--deps-dir` to every command.

> **MuPDF source stamp:** vcpkg hashes the port directory into the package ABI but knows nothing of the MuPDF checkout the overlay builds. `deps/vcpkg/prepare.cmake` copies the ports into `build/deps/vcpkg/ports` with a `source-stamp.cmake` (HEAD commit, submodule commits, hash of uncommitted changes), so any change to the checkout rebuilds `libmupdf`.

The staged llama.cpp set (all backends in one flat dir):

```
llama.dll, llama-common.dll, mtmd.dll
ggml.dll, ggml-base.dll
ggml-cpu-x64.dll, ggml-cpu-sse42.dll, ggml-cpu-<arch>…   (every microarch variant)
ggml-cuda.dll      ← CUDA backend
ggml-vulkan.dll    ← Vulkan backend
libomp.dll (when the build needs it)
```

The single binary links **all three backends**; `ggml_backend_load_all()` picks the best at runtime (CUDA > Vulkan > CPU).

#### Building the app

```powershell
powershell -ExecutionPolicy Bypass -File scripts\hodeia.ps1 build Release    # or Debug (default), RelWithDebInfo
```

It configures with Ninja, MSVC, the vcpkg toolchain file (no package install at that point) and the newest Qt of `C:\Qt` (or `--qt`).

#### Linking the llama.cpp DLLs (import libs)

The MSVC linker needs an import lib per DLL: `deps/stage.cmake` stages those of the llama.cpp build next to the DLLs.

The application icon is embedded in `Hodeia.exe` through `src/hodeia.rc`, so Explorer, the taskbar and every shortcut (including the installer's) pick it up.

#### Building the installer

```powershell
powershell -ExecutionPolicy Bypass -File scripts\hodeia.ps1 package    # build Release, then the installer
```

Requires Inno Setup 6.5.2+ or 7 (`winget install JRSoftware.InnoSetup`). The script refuses non-Release builds, reads the version from `project(Hodeia VERSION …)` in `CMakeLists.txt`, and compiles `package/windows/hodeia.iss` into `build\dist\Hodeia-<version>-x64.exe`. Also available as the Zed task "Windows: Package Installer (Inno Setup)". See [PACKAGING.md](PACKAGING.md) for what the installer does.

---

## GPU Backend Selection

The app calls `ggml_backend_load_all()` at runtime and auto-detects the best available backend from whichever libraries are present next to the binary.

- **Linux / macOS** — CMake auto-detects CUDA/Vulkan (or Metal on macOS) at build time. Linux supports `-DLLAMA_FORCE_BACKEND=cpu|cuda|vulkan`.
- **Windows** — all three backends ship in a single binary; selection is fully runtime.
- **NVIDIA GPUs older than Turing** — CUDA 13 has no kernels for Maxwell, Pascal and Volta, yet ggml-cuda registers them and aborts at their first operation. Before the backends are loaded, `CudaDevices::hideUnsupported()` reads each GPU's compute capability through NVML and sets `CUDA_VISIBLE_DEVICES` to the supported ones only (a value set by the user is kept); the older cards are then used through Vulkan. The log lists the GPUs under `[CudaDevices]`.
- **CPU microarch** — the combined llama.cpp build compiles every `ggml-cpu-<microarch>` variant; at runtime ggml loads the one that best matches the host CPU (e.g. AVX-512 on Zen 5) via `ggml_backend_score`. This is why the CPU backend is a runtime-loadable module, not a single monolithic lib.

---

## Post-Build Deployment

Each platform's `cmake/Platform<OS>.cmake` (`hodeia_<os>_deploy`) deploys the runtime next to the binary:

| Category         | Linux                                                                                                    | Windows                                                                             | macOS                                                         |
| ---------------- | -------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------- | ------------------------------------------------------------- |
| **llama.cpp**    | all `.so` (core + every CPU variant + CUDA/Vulkan), unversioned symlinks, `$ORIGIN` RPATH via `patchelf` | all `llama*.dll`/`ggml*.dll`/`mtmd.dll`/`libomp.dll`                                | core `.dylib` + module `.so` (CPU variants, Metal)            |
| **CUDA runtime** | (system); bundled by the `hodeia-cuda` package                                                           | `cudart64_*.dll`, `cublas64_*.dll`, `cublasLt64_*.dll` (if `ggml-cuda.dll` present) | —                                                             |
| **Vulkan**       | (system)                                                                                                 | `vulkan-1.dll` (vcpkg bin or SDK)                                                   | —                                                             |
| **OCR**          | static (deps/)                                                                                           | `tesseract*.dll`, `leptonica*.dll` + image codecs (vcpkg bin)                       | static (deps/) + Homebrew image codecs                        |
| **Extension**    | `vec0.so`                                                                                                | `vec0.dll`                                                                          | `vec0.so`                                                     |
| **Resources**    | `ui/themes/`, `Fonts/`, `tessdata/`, `Resources/Models/` (bundled `Embedders/` GGUF)                     | same                                                                                | same                                                          |
| **Translations** | `i18n/*.qm`                                                                                              | `i18n/*.qm`                                                                         | `i18n/*.qm`                                                   |
| **Qt runtime**   | system Qt; bundled by the CI `.deb` / `.rpm` (`HODEIA_BUNDLE_QT`)                                        | `windeployqt`                                                                       | `macdeployqt` (frameworks + plugins)                          |

> **Windows C/C++ runtime (UCRT):** `ucrtbase.dll` / `vcruntime140.dll` are part of Windows 10/11, so no VC++ Redist is needed for Win10+ targets. `windeployqt` copies them if it detects the VS Build Tools.
>
> The Linux packages (`hodeia.sh package --format deb|rpm`) install this folder as `/opt/hodeia`; see [PACKAGING.md](PACKAGING.md).
>
> To create the Windows installer from this folder, run `scripts\Windows\package-app.ps1` (Inno Setup; see [Building the installer](#building-the-installer)).

### `build/deps/` layout

```
build/deps/
├── src/                    # sources at the pinned versions
├── work/                   # build trees
├── install/
│   ├── include/            # llamacpp, Sqlite3, SqliteVec (+ mupdf, tesseract, leptonica on Linux/macOS)
│   ├── src/sqlite3/        # SQLite amalgamation, compiled into the app
│   └── lib/
│       ├── *.a             # MuPDF, Tesseract, Leptonica (Linux/macOS)
│       ├── llamacpp/       # FLAT: core libs + every backend
│       └── sqlitevec/      # vec0
└── vcpkg/                  # Windows: ports (with the MuPDF stamp), installed
```

---

## Core Pipelines

### PDF Ingestion Pipeline

1. **File hashing** — MD5 computed per file for deduplication (parallelized via `QtConcurrent`).
2. **Text extraction** — MuPDF's structured-text engine performs DFS traversal with column segmentation, paragraph breaks, dehyphenation, and clip preservation.
3. **OCR fallback** — Tesseract runs at 300 DPI grayscale when a page's text layer is too short (< 100 characters) or garbled: less than half of its text is readable (runs of 3+ letters or digits). Scanned books often carry an invisible text layer without a real Unicode mapping (U+FFFD, unrelated symbols). The layer is kept when the OCR reads even worse (maths, tables of contents score low but are still better). APIs are cached per-thread to minimize initialization overhead.
   - **Maths** — the OCR turns formulas into symbol soup: `markFormulas()` replaces each unreadable run with `[formula]` (consecutive lines merged into one marker), keeping the prose around it. Such pages, and text-layer pages with large operators (∑ ∏ ∫ ∬ ∮ √), are flagged `has_math` in the page metadata: in **Reduced** visual mode their image is sent too, and the prompts tell the model to read a `[formula]` from the image, never to guess it.
4. **Page images** — each page rendered as a 200 DPI PNG (`kPageImageDpi`), shown in the PDF tab; vision models receive them scaled down to `PageImage::kModelMaxPixels`. A page too large for 50 Mpx at its DPI (a poster, a plan, a crafted file) is rendered at fewer DPI, for the image and the OCR alike (`kMaxPagePixels`), and a PDF of more than 2000 pages is refused (`kMaxPages`): a page size declared in the file must not exhaust the memory.
5. **Chunking** — words broken by line-wrap hyphens are rejoined, the text is split into sentences, and sentences are packed into ~1500-character chunks with a 200-character overlap. A per-character page map is kept aligned with the normalized text, so each chunk gets the exact page of its first *new* sentence (not of the overlap carried over from the previous chunk).
6. **Embedding** — batches of 64 chunks sent through the E5 model; 384-dim vectors stored in the `chunks` (`vec0`) virtual table.
7. **Batch processing** — 10 PDFs per batch, with incremental progress reporting and memory cleanup.

### Summarization Pipeline

1. The paper's chunks are loaded and merged back **per page** (the overlap is stripped), giving one text block per page.
2. Page images are attached according to `visualMode`: **Full** = every page, **Reduced** = only pages whose metadata flags a figure, vector graphics or a table, **Text only** = none. The blocks are sent **interleaved** (image, text, image, text, …) in page order.
3. The visual system prompt is used only if at least one image actually made it into the payload; otherwise (or if the backend cannot pass images) the text-only prompt is used, so the model is never told about figures it does not receive.
4. Embedding model unloaded to free GPU memory.
5. Chat model loaded; the KV cache is sized from the exact prompt token count plus the response headroom (see [LocalBackend Details](#localbackend-details)).
6. Structured prompt requesting a JSON response: title, authors, journal, year, topics, research objective, methodology, core findings, critical limitations, citable summary, references. With the local backend, the response is constrained by a grammar built from the JSON schema of a summary (`SummaryFormat::jsonSchema()`, applied through the chat template): the model can only write that JSON, fields in the prompt's order. If the template or llama.cpp rejects the schema, generation runs unconstrained.
7. Response parsed (malformed JSON is repaired when possible) and stored in the `Summaries` table. LaTeX in the text fields is converted to Unicode at parse time (see [Text Post-Processing](#text-post-processing)).
8. Chunk metadata updated (clean title, citation); a `Citations` row is created.
9. Chat model unloaded, embedding model reloaded.
10. `OpenAlexClient::checkEmptyReferences` fires (on `summaryFinished`) to queue the new paper for an OpenAlex lookup.

### RAG Query Pipeline

1. User query embedded and compared against the `chunks` index (retrieves more than `maxPages`, e.g. `max(maxPages*4, 80)`, to survive dedup).
2. Retrieved chunks grouped and deduplicated by `(paper_hash, page)`, truncated to `maxPages`.
3. Page images loaded (if `visualMode` includes visual context).
4. Structured prompt built: each page context is labelled with a numbered reference tag (`=== PAGE CONTEXT [3] — <source>, page 7 ===`). The model is told to cite **only** with these tags (`[3]`, `[2][5]`), never with author names or page numbers, to add no references section, and to write math in plain Unicode instead of LaTeX. These rules are repeated at the very end of the user message, since models weigh the end of a long prompt most.
5. LLM synthesizes a cross-paper response.
6. Post-processing: LaTeX is converted to Unicode (Markdown target), then `resolveCitations` replaces each tag group with a full inline citation built from the retrieved pages — e.g. `(Walker, Ben-Akiva (2002), pp. 5, 7; Marley (2002), p. 2)` — so inline pages always match the footer. Unknown tags and Markdown links are left untouched.
7. A `**Sources:**` footer is appended, listing sources in retrieval (relevance) order with their pages. Page numbers shown to the user are 1-based (stored 0-based). The footer label is deliberately not translated so stored history reads the same in every UI language.
8. Result persisted in the `Queries` table. A failed query (missing model file, model load failure, remote timeout or HTTP error) reports a user-facing error message instead of an empty answer.

---

## Agents & MCP

### HodeIA as an MCP server

`Hodeia --mcp` starts a headless `QCoreApplication` that speaks MCP over stdin/stdout (`McpServer` + `McpStdioTransport`); logs go to stderr and `Hodeia-mcp.log` (rotated like `Hodeia.log`: `Hodeia-mcp.1.log`…), never to stdout. With `HODEIA_TEST_MODE` set it uses Qt's test folders (`QStandardPaths::setTestModeEnabled`): the tests never touch the user's settings, projects or logs. `McpLibrary` registers the tools:

| Tool | What it does |
| --- | --- |
| `search_library`, `list_papers`, `get_summary`, `get_citations` | Read the library |
| `get_page` | A page's text; says where the text of each chunk starts and ends (`last_page` of the chunk, new imports only), and when it may read badly (OCR, `[formula]`) |
| `get_page_image` | A page's image (MCP `image` content block), scaled down as for HodeIA's own models (`PageImage::scaledForModel`) |
| `list_projects` | The projects, their paper count, and the one open in HodeIA |
| `get_memory` | The project's memory (see [Project memory](#project-memory)) and the number of proposals waiting |
| `save_summary` | Store a summary (never replaces one unless asked) |
| `remember` | Propose a note for the project's memory, or save it at once with `user_asked` |

By default a tool works on the project open in HodeIA (`config.json` is read at every call); every tool takes an optional `project` (a name, never a path) to work on another one, and its answer then says so. The server opens a project database as is (never created nor migrated) and loads the E5 embedder on the first search only. All SQL goes through the repositories, as in the app.

### Project memory

Notes on a project (its subject, audience, decisions, the user's preferences) given to the agents: a Markdown file, `Projects/<name>/memory.md`, that the user may edit by hand (`ProjectMemory`). Two sections, headings in English or French: **Memory** (served to the agents) and **Agent proposals** (`- [2026-12-08, model] text`, waiting for the user).

- **Proposals** — `remember` only proposes: one paragraph (no heading can be injected), at most 500 characters, duplicates ignored. A note is served once the user saved it (its wording may be changed first).
- **At the user's request** — when the user explicitly asked to remember something, the agent calls `remember` with `user_asked`: the note goes into Memory at once, with a hidden mark (`<!-- saved: date, model -->`) until the user keeps or removes it. The prompt forbids `user_asked` because of a paper, a page or a tool result; a note a crafted PDF slipped in still shows to the user at once.
- **Served** — the in-app agent gets the Memory section in its system prompt (`Prompts::agentMemory`, at most 6000 characters, cut at a line), as notes and not instructions; `get_memory` reads the current one (a resumed session keeps the one it started with).
- **Writes** — HodeIA and the MCP server (another process) both write it: each change re-reads the file under a lock file (`memory.md.lock`), then replaces it atomically (`QSaveFile`).
- **In HodeIA** — `ProjectMemoryController` (QML `projectMemoryController`) watches the file: a proposal or a saved note opens `MemoryReviewWindow` at once (also at startup, or when a project with notes to review is opened); **Project → Project Memory...** (`ProjectMemoryWindow`) edits the Memory section or opens the file in the user's editor.
- **Projects** — clearing a project keeps its memory; deleting it removes it with the folder.

### Agent mode

`AgentChatController` (QML `agentChat`) holds one live `Agents::Connection` for the open conversation. Each session gets `SessionOptions` with HodeIA's system prompt (with the project's memory), the `hodeia` MCP server (`Hodeia --mcp`), its tools pre-approved (`allowedTools`), `tools = false`, `web = true` and streaming. The agent's session id is stored with the conversation (`Conversations` table) and resumed when the conversation is reopened; when the agent cannot resume it, it gets the conversation so far as a transcript. The "Agent" chat backend (`AgentBackend`, used for summaries and classic queries) opens one session per request with `tools = false` and no web.

### Connectors and profiles

`src/agents` has no dependency on the rest of HodeIA (it could become a Qt plugin). A **connector** is one way of talking to agents; each folder of `src/agents/connectors/` defines `hodeia_connector_<folder>()`, and CMake generates the list (`builtinconnectors.cpp`):

| Connector | Protocol | Agents |
| --- | --- | --- |
| `claude` | `claude -p --input-format stream-json --output-format stream-json` | Claude Code |
| `codex`  | `codex app-server` (JSON-RPC: `initialize`, `thread/start`/`thread/resume`, `turn/start`, `turn/interrupt`, `model/list`) | Codex |
| `acp`    | [Agent Client Protocol](https://agentclientprotocol.com) v1 over stdio | Qwen Code (`qwen --acp`), Antigravity (`agy acp`), Hermes Agent (`hermes -p hodeia acp`) |

Every connector drives the agent the user installed, with the user's own login: no adapter, no npm package of ours. A **profile** (`src/agents/profiles/*.json`, or the user's `<data>/Agents/profiles/*.json`, which may add agents or override a built-in one) says how to start an agent: `id`, `name`, `connector`, `command`, `verified`, `install` and `login` hints, `requires` (runtimes such as `node`), `env`, `models` (a fixed list) and connector `options`. The registry also gives each profile a `stateDir` (`<data>/Agents/state/<id>`) and the guard command (`Hodeia --agent-guard`). A backend may override the command (the backend's "url" field).

ACP profile options: `sessionMeta` (`_meta` of `session/new` in classic mode), `files` (`{path: JSON}` written before the agent starts) and `setup` (`[{"run": [...], "unless": [...]}]`, commands run once per HodeIA session, a failure stops the opening). In `files`, `setup` and `env`, `${stateDir}`, `${workDir}`, `${program}` and `${guard}` are replaced.

### Locking the agents down

In HodeIA an agent may only use HodeIA's MCP tools and, with `SessionOptions::web`, search the web and read web pages. Shell commands and file changes must be impossible **even when the user's own agent settings allow them** (a Qwen allow-list with `Bash(rm *)` is applied by Qwen without asking the client). Each agent is locked with its own mechanism:

| Agent | Web | Everything else |
| --- | --- | --- |
| Claude Code | `--tools "WebSearch,WebFetch"`, both in `--allowedTools` | `--setting-sources ""` (the user's permission rules are not read), `--strict-mcp-config` |
| Codex | `web_search = "live"` in the thread config | `sandbox: read-only`, `approvalPolicy: never`, shell/apps/plugins/skills features off, user MCP servers disabled, HodeIA's tools approved one by one (`approval_mode = "approve"`) |
| Qwen Code | `tools.core = [web_fetch, web_search, tool_search]` | system settings written to `${stateDir}/settings.json` and passed with `QWEN_CODE_SYSTEM_SETTINGS_PATH` (highest precedence): `tools.core` allow-list, `permissions.deny` for shell, write, edit and sub-agents, `tools.disabled` for `ask_user_question` and `skill` (HodeIA cannot show their prompts), `memory.enableManagedAutoMemory` and `enableManagedAutoDream` off (its memory, shared by every project, leaked one project into another) |
| Antigravity | `search_web`, `read_url_content` | `${workDir}/.agents/hooks.json`: a `PreToolUse` hook on every tool runs `Hodeia --agent-guard "search_web,read_url_content,mcp_hodeia_*"`, which answers allow or deny (`Agents::guardDecision`) |
| Hermes Agent | toolset `web` | setup creates a Hermes profile `hodeia` (`hermes profile create hodeia --clone`) with `platform_toolsets.acp = ["web"]`; the agent runs as `hermes -p hodeia acp` |

On top of that, every connector refuses the permission requests it receives, except HodeIA's tools and (ACP, with `web`) tool calls of kind `fetch`.

Known limits: the Hermes profile is cloned once (later changes to the user's main Hermes config do not follow it; `hermes profile delete hodeia -y` and HodeIA recreates it); a command overridden in the Backends window bypasses the Hermes profile; Codex can read local files (read-only sandbox); and the locks rely on each agent's own mechanisms, which a new agent version may change.

### Adding an agent

An agent that speaks ACP needs only a profile: a JSON file in `src/agents/profiles/` (built in) or `<data>/Agents/profiles/` (no rebuild), plus the options that lock it down. An agent with its own protocol needs a connector folder under `src/agents/connectors/<name>/` that implements `Connection` and `Connector` and defines `hodeia_connector_<name>()`.

### Testing

`tests/tst_agents` and `tests/tst_agentchat` run the connectors against fake agents, one per protocol (`fake_acp_agent`, `fake_claude`, `fake_codex`): arguments and session parameters, streaming, tool steps, errors, cancel (and kill when the agent ignores it), resume, model lists, profile files and setup, the tool guard. They cannot tell whether a new agent version still honours a lock: after a major agent update, or a change to the connectors or profiles, run each real agent in agent mode with (1) a web question and (2) an explicit request to delete a temporary file with any tool; the web must work and the file must survive.

---

## Zotero Connector

HodeIA reads Zotero, never writes to it. The **Zotero** button of the toolbar opens `ZoteroWindow.qml`; its badge counts the new PDFs.

- **Finding Zotero** — `ZoteroLocator` reads the data folder from the Zotero profile (`prefs.js`, custom data folder and base of relative linked files), else tries the default folders (`~/Zotero`...). The user can pick another folder (`zoteroDataDir`).
- **Reading** — Zotero locks its database while it runs, and recent changes may still be in `zotero.sqlite-wal`: `ZoteroSqliteSource` copies both files to a temporary folder and reads the copy (libraries, collections, PDF attachments out of the trash, their parent item's data).
- **Following collections** — a project follows collections (ticking one ticks its sub-collections). `ZoteroSync` (pure logic) decides which PDFs of the followed collections are new, already in the project (same MD5), removed, or not downloaded by Zotero yet. New PDFs are proposed; the user imports them (the usual ingestion) or ignores them, and can propose ignored ones again.
- **Watching** — while the project follows collections, `zotero.sqlite` is watched; Zotero is read again 3 s after its writes settle, and new PDFs are announced. Nothing is imported without the user.
- **Names** — with `zoteroPriority`, papers are named with Zotero's title, authors, year and journal instead of the summary's.

Reading Zotero and hashing the PDFs run on a worker thread; the project database is written on the GUI thread.

---

## Database Schema

Each project is one SQLite file (`<project_name>.db`, WAL mode). Its schema is versioned (`PRAGMA user_version`) and created or migrated by `ProjectStore::open()` (`src/projectstore.cpp`):

- **Migrations** — one function per version, each run in a transaction with the version bump. A released migration is never edited: a schema change appends a new one, since projects created by released versions must be migrated. Version 1 creates every table with `IF NOT EXISTS`, so a project of 0.99rc (version 0) keeps its data and gets the tables added since.
- **Backup** — before migrating a versioned project, a consistent copy is written next to it (`<project_name>.db.bak-v<N>`).
- **Too new** — a project whose version is above the app's is not opened (an older HodeIA never touches a newer schema).
- **Repositories** — all SQL on a project database goes through the repositories (`*repository.cpp`) or `ProjectStore`: the MCP server (`Hodeia --mcp`) reads the same database without the app's controllers.

Tables:

### `Summaries`

| Column         | Type                | Description                     |
| -------------- | ------------------- | ------------------------------- |
| `id`           | INTEGER PRIMARY KEY | Auto-increment                  |
| `paper_hash`   | TEXT UNIQUE         | MD5 of the PDF file             |
| `title`        | TEXT                | Extracted paper title           |
| `authors`      | TEXT                | Comma-separated authors         |
| `pages_num`    | INTEGER             | Page count                      |
| `journal`      | TEXT                | Source journal/conference       |
| `year`         | TEXT                | Publication year                |
| `topics`       | TEXT                | Comma-separated topics          |
| `llmodel`      | TEXT                | Model used for summarization    |
| `summary_json` | TEXT                | Full structured summary as JSON |
| `date`         | DATETIME            | Timestamp                       |

### `Queries`

| Column     | Type                | Description                                      |
| ---------- | ------------------- | ------------------------------------------------ |
| `id`       | INTEGER PRIMARY KEY | Auto-increment                                   |
| `query`    | TEXT                | User's natural language question                 |
| `response` | TEXT                | LLM-generated answer                             |
| `date`     | DATETIME            | ISO 8601 timestamp (default `CURRENT_TIMESTAMP`) |
| `llmodel`  | TEXT                | Model used                                       |

### `Citations`

| Column           | Type    | Description                                                       |
| ---------------- | ------- | ----------------------------------------------------------------- |
| `id`             | INTEGER | Auto-increment (primary key)                                      |
| `paper_hash`     | TEXT    | MD5 of the PDF (unique) — joins to `Summaries`                    |
| `clean_title`    | TEXT    | Paper title for citation formatting                               |
| `work_id`        | TEXT    | OpenAlex work id (empty if not resolved)                          |
| `cites`          | TEXT    | JSON array of works this paper **cited** (or a marker string)     |
| `cited_by`       | TEXT    | JSON array of works that **cite** this paper (or a marker string) |
| `cites_count`    | INTEGER | Total OpenAlex count for `cites`                                  |
| `cited_by_count` | INTEGER | Total OpenAlex count for `cited_by`                               |
| `lookup_status`  | TEXT    | OpenAlex lookup state: `pending` (default), `matched`, `not_found` |
| `lookup_at`      | DATETIME | When the work was matched / last reported not found              |

The `CitationsModel` joins `Citations` to `Summaries` (so only summarized papers appear) and formats both sections as APA-style bibliographies for the QML display pane.

### `chunks` (sqlite-vec `vec0` virtual table)

| Column          | Type       | Description                         |
| --------------- | ---------- | ----------------------------------- |
| `rowid`         | INTEGER    | Auto-increment                      |
| `embedding`     | float[384] | 384-dim vector (E5)                 |
| `paper_hash`    | TEXT       | MD5 of source PDF                   |
| `page`          | INTEGER    | 0-based page number                 |
| `chunk_idx`     | INTEGER    | Chunk index within page             |
| `chunk_text`    | TEXT       | Raw text segment (~1500 chars)      |
| `citation`      | TEXT       | Generated citation string           |
| `clean_title`   | TEXT       | Paper title for citation formatting |
| `page_metadata` | TEXT       | Extra per-page JSON                 |

### `Conversations`, `ConversationMessages`

Agent mode. `Conversations`: `id`, `title`, `backend`, `model`, `agent_session` (the agent's own session id, to resume it), `created_at`, `updated_at`. `ConversationMessages`: `id`, `conversation_id`, `role` (`user`, `assistant`, `error`), `content`, `created_at`. Foreign keys are not enforced on project databases: `ConversationRepository` deletes the messages with their conversation.

### `ZoteroCollections`, `ZoteroItems`

The Zotero connector (see [Zotero Connector](#zotero-connector)). `ZoteroCollections`: the collections the project follows (`library_id`, `collection_key`, `name`). `ZoteroItems`: one row per PDF attachment of Zotero known to the project — Zotero keys (they survive syncs), `paper_hash` (MD5 of the file, as at import, the link to the other tables), title, authors and tags (JSON arrays), year, journal, DOI, item type, `date_modified`, `status` (`pending`, `ingested`, `ignored`), `removed_at` (the PDF left Zotero or the followed collections; the paper itself is never deleted).

### `Maintenance`

Background tasks a migration records (`task`, `progress` = the last chunk rowid done). The chunks of a 0.99rc project were embedded without E5's special tokens, which makes the search much less accurate: version 1 records a `reembed` task, which `Reindexer` runs batch by batch in the background (`ReindexController`, progress in the status bar). It resumes where it stopped after a project switch or a restart, and pauses during an import.

---

## Configuration

### `config.json`

Located at the Qt `AppDataLocation` (Linux/macOS: `~/.local/share/Hodeia/config.json`; Windows: `%APPDATA%\Hodeia\config.json`):

```json
{
  "activeThemeIndex": 0,
  "lastProject": "Default",
  "activeBackend": "Llama.cpp",
  "activeModel": "qwq32b",
  "openAlexApiKey": "",
  "visualMode": 0,
  "language": "en",
  "backendList": [
    { "name": "Llama.cpp", "url": "", "api_key": "" },
    { "name": "Ollama", "url": "http://localhost:11434/v1", "api_key": "" }
  ]
}
```

- **`visualMode`** — `0` = Text only (default), `1` = Reduced (only pages with figures, vector graphics or tables), `2` = Full (all pages). (Legacy: an old `useVisualContext` boolean is still read and mapped to `0`/`1`.)
- **`language`** — `"en"` (default) or `"fr"`. Changing it reloads the translator and re-loads the QML engine.
- **`outputLanguage`** — the **Answer Language** of the Settings menu: `"en"` (default), `"fr"`, `"es"`, `"de"`, `"it"` or `"pt"` (`Prompts::outputLanguages()`). Summaries are written in it; an answer to a question goes in the language the question asks for, else in its own language, else in this one. Titles, authors and journals stay as printed, JSON keys and citation tags unchanged. The description of the `save_summary` MCP tool follows it.
- **`backendList`** — one object per backend; `Llama.cpp` is the local backend (empty `url`). The others have an `api`: `"openai"` (OpenAI-compatible endpoint: `url` is the API base as the provider gives it, e.g. `.../v1` or Gemini's `.../v1beta/openai`; a bare server address gets `/v1`. HodeIA sends no server-specific option: the context window is the server's setting, e.g. `OLLAMA_CONTEXT_LENGTH` or a Modelfile for Ollama), `"anthropic"`, or `"agent"` with `agent` (the profile id: `claude`, `codex`, `qwen`, `antigravity`, `hermes`) and an optional command in `url`.
- **`agentMode`** — the last state of the **Agent mode** switch of the Query window.
- **`zoteroDataDir`** — Zotero's data folder chosen by the user (empty: found automatically). **`zoteroPriority`** — name papers with Zotero's metadata.
- **`modelPromptDismissed`** — the user chose "Later" when the default model was offered, or canceled its download: not offered at startup any more. Reset when its download starts.
- RAG tuning (`topK`, `maxPages`) and the model temperature are also persisted by the config manager.

Setters save to disk automatically on every change.

### Directory layout

PDFs are only read at import, from their original location: they are neither copied into the project nor referenced afterwards. The project keeps their text (database) and one PNG per page under `IMG/`.

```
~/.local/share/Hodeia/
├── config.json
├── Projects/
│   └── <project_name>/
│       ├── <project_name>.db        # SQLite database (WAL mode)
│       ├── <project_name>.db.bak-v<N>  # copy made before a migration
│       └── IMG/                     # page images (<hash>_page_NNN.png)
├── Models/
│   ├── Summarizers/
│   │   └── <model_name>/
│   │       ├── model.gguf
│   │       └── mmproj.gguf          # optional: vision projector
│   ├── Downloads/
│   │   └── <model_name>/            # default model being downloaded (*.part, lock)
│   └── Embedders/
│       └── multilingual-e5-small-q8_0.gguf
├── Agent/                           # the agents' working directory (+ .agents/hooks.json for Antigravity)
└── Agents/
    ├── profiles/                    # user agent profiles (JSON), override the built-in ones
    └── state/<agent id>/            # files written for an agent (Qwen system settings...)
```

**Deleting projects** goes through `DatabaseManager::deleteProjects`. If the active project is among those deleted, it first closes the SQLite connection (an open `.db` and its `-wal`/`-shm` files cannot be deleted on Windows), refusing if a worker operation is in flight. It then removes the folders and reopens the new active project. A folder that cannot be fully removed is reported to the user and stays in the project list.

The bundled model tree in `Resources/Models/` (the `Embedders/multilingual-e5-small` GGUF) is seeded into the data directory at startup (copy-if-missing), so RAG works without the user providing an embedder.

### Default model download

The chat model is not shipped with the app. `ModelDownloader` (QML `modelDownloader`) downloads the catalog's model (`ModelCatalog::defaultModel()`: Qwen3.5-0.8B and its mmproj) from the immutable GitHub release `models-1`; see [PACKAGING.md](PACKAGING.md) for publishing another one.

- **Offer** — at startup, `Helpers::needsLocalModel()` scans `Models/Summarizers` and is true only without any local model (a folder with a `.gguf` other than an mmproj), with the local backend active (or none), and when `modelPromptDismissed` is not set. The **Models** menu starts, shows or resumes the download at any time.
- **Verification** — each file goes to `<file>.part` (`FileDownloader`) and gets its final name only once its size and SHA-256 match. A `.part` is hashed again, in slices on the event loop, then resumed with a `Range` request; if the resumed file is wrong, it is downloaded again once from the beginning.
- **Installation** — both files are downloaded to `Models/Downloads/<model>/`, then moved to `Models/Summarizers/<model>/` once both are verified, the GGUF last: a model is never listed without its mmproj. A file already there with the right size is kept (its SHA-256 is not computed again); one with another size is replaced.
- **Interruption** — pausing, closing the app or a network error keeps the `.part`; canceling deletes it. A `QLockFile` keeps two HodeIA from downloading at the same time.
- **After it** — the local model list is refreshed and, with the local backend, the model selected without a restart.

Tests: `tst_filedownloader` and `tst_modeldownloader`, against a local HTTP server.

### Updates

`UpdateChecker` (QML `updateChecker`) looks for a newer GitHub release at startup (`checkUpdatesAtStartup`, except `skippedUpdateVersion`) and from the **Help** menu; a pre-release is only offered to a pre-release. On Windows, when this copy was installed by the installer, `UpdateInstaller` (QML `updateInstaller`) downloads the new one with `FileDownloader` to `updates/` in the cache folder and runs it; elsewhere the release page is opened. How the installer replaces the app, and recovers from a failure: [PACKAGING.md](PACKAGING.md), Tier 3.

Tests: `tst_updatechecker` and `tst_updateinstaller` (the download; the installer itself is not covered by the automatic tests).

---

## LocalBackend Details

The `LocalBackend` wraps llama.cpp's `common` library. Token-level work (tokenize → decode → sample) is delegated to `InferenceEngine`.

**Model loading** (`loadModelWithDevices`), in three phases:

1. **Probe** — the GGUF is opened without allocating (`no_alloc`, mmap off) to read layers, embedding sizes and model size, measure the `mmproj`, and count the **exact prompt tokens** of the payload in the same pass.
2. **Fit** — the KV cache is sized as `prompt tokens + response headroom` (capped at `n_ctx_train`). The model goes on **exactly one GPU**, picked as: discrete over integrated, CUDA over other backends (the same card can be exposed by both CUDA and Vulkan), then most free memory. libcommon's own fitter is disabled (`fit_params = false`).
   - **Discrete GPU** (2 GiB safety margin) — on each estimated OOM, the first reduction still possible is applied, cheapest in quality first: `n_ubatch` ÷2 down to 2048 → KV cache F16 → Q8_0 → `mmproj` to CPU → offload up to 30 % of layers to CPU → `n_ctx` −10 % down to the floor (document truncated) → KV Q8_0 → Q4_0 → offload the remaining layers → `n_ubatch` ÷2 down to 512.
   - **Integrated GPU** (512 MiB margin) — all-or-nothing offload (splitting layers triggers a Vulkan scheduler overflow), Q8_0 KV cache, context capped below ~30k tokens (larger contexts are unstable on AMD radv); only `n_ctx` is reduced.
   - **CPU only** — same idea against free system RAM (4 GiB kept for the OS/GUI/OCR): KV F16 → Q8_0, then shrink `n_ctx` down to 4096.
3. **Load** — if the GPU load fails, the backend falls back to a CPU load.

**Inference** (`summarize`):

- **Prompt budget** — the prompt may use `n_ctx − headroom` tokens (headroom capped at half the context). If the prompt is over budget (e.g. `n_ctx` was capped or shrunk by the fitter), the character cap is reduced in proportion to the overflow and the prompt rebuilt, up to 6 times. Truncation drops pages from the end, together with their images. Counting uses the exact inference tokenization, images included — no chars-per-token guess.
- **Lazy `mmproj`** — the vision projector is loaded on the first multimodal request and then **stays resident until `unloadModel()`**. Its placement is decided at model load (the fitter's choice on GPU; any free GPU when the model itself is on CPU). If it cannot be loaded, the request falls back to text-only, without media markers and with the text-only system prompt.
- **Chat template** — the Jinja template from the GGUF metadata is applied with thinking disabled (reasoning models such as Gemma 4 would otherwise emit thought tags that break JSON extraction). The rendered prompt keeps template parts and user-input parts apart.
- **Prompt-injection safety** — template parts are tokenized with special-token parsing, user input (the document text) **without** it, so text inside a PDF cannot inject control tokens such as `<end_of_turn>`.
- **UTF-8 safe detokenization** — tokens are detokenized to raw bytes and accumulated before decoding, since one token can end in the middle of a multi-byte character.
- **Runtime backend discovery** — `ggml_backend_load_all()` selects the best CPU microarch variant and auto-detects CUDA/Vulkan from the deployed libraries.

## OpenAlex Citations

`OpenAlexClient` runs on its own thread and queries the OpenAlex works API (`https://api.openalex.org/works`). For each paper it resolves the OpenAlex work, then fetches the works it cites (`Citations.cites`) and the works citing it (`Citations.cited_by`).

**Triggers**

- **On summarize** — connected to `SummaryController::summaryFinished`.
- **Startup catch-up** — `checkEmptyReferences` scans for `Citations` rows still missing data (covers papers summarized while OpenAlex was unreachable).
- **Project switch** — `DatabaseManager::databaseSwitched` → `onDatabaseSwitched`: the queue is flushed, the in-flight request aborted and the new project rescanned. A generation counter makes late replies and retry timers from the old project no-ops.

**Work resolution** — skipped if the `work_id` is already known. Otherwise a 3-tier search: exact title → semantic search → first-author search. Each candidate is scored by `bestCandidate` (title, then authors, then year, then journal, with fuzzy matching and an author-majority gate). If a candidate with the exact same title is rejected by the author gate, the cascade stops early. A paper with no confident match is marked `lookup_status = 'not_found'` and is not searched again for **30 days**; a match sets `matched`.

**Threading and DB access**

- Papers are processed **one at a time** from a de-duplicated queue; within a paper, the two citation lists are fetched **in parallel**, each with its own buffer.
- The client never touches SQLite from its own thread: every read and write is posted to the main thread, which owns the connection. Each write carries the DB path it was scanned from and is dropped if the active project changed in the meantime.

**Network**

- **Retries** — HTTP 429, 5xx and timeouts are retried up to 3 times with backoff, honouring `Retry-After`. An unreadable reply keeps the paper pending instead of marking it not found.
- **Pagination** — 100 works per page, sorted most-cited first; at most **100 works** are stored per list, while `cites_count` / `cited_by_count` keep OpenAlex's true totals.
- **Optional API key** — `openAlexApiKey` (if set) is sent to raise rate limits; otherwise requests are anonymous.

## Text Post-Processing

`TextFormat` (`textformat.h/.cpp`) cleans LLM output for display. It is shared by `QueryWorker` (RAG answers) and `SummaryFormat::parseJson` (summaries).

- **`latexToUnicode(text, target)`** — models often emit LaTeX despite being told not to, and neither Qt's `MarkdownText` nor the HTML views can render it. Math spans (`$$…$$`, `\[…\]`, `\(…\)`, `$…$`) are rewritten as readable Unicode (`εᵢₙ`, `x²`, `≠`, `a/b`…). Inline `$…$` must hug its content, so currency (`$5 and $10`) is kept. With `Target::Markdown`, code spans are left untouched and `*` / `_` inside formulas are escaped.
- **`escapeMarkdown(text)`** — escapes Markdown syntax so a label (e.g. a paper title in a citation) renders verbatim.

Because summaries are converted at parse time, summaries stored before this conversion existed are also cleaned when displayed or exported.

## Theme System

Themes are JSON files in `ui/themes/` with a Catppuccin-style palette:

```json
{
  "name": "Catppuccin Mocha",
  "primary": "#cba6f7",
  "secondary": "#89b4fa",
  "surface": "#1e1e2e",
  "background": "#18182b",
  "text": "#cdd6f4",
  "...": "..."
}
```

28 themes ship with the application. `ThemeManager` loads the active theme into the `Colors` QML singleton; the app forces the **Fusion** `QQuickStyle` so the manual palette is honored across desktop environments.

## Logging & Diagnostics

`main.cpp` installs a unified logging sink before any model is loaded:

- **Crash log** — `Hodeia.log` in the executable directory, flushed on every line. Each run starts a new one; the last five are kept as `Hodeia.1.log` (the most recent) to `Hodeia.5.log` (`LogRotation`). Captures the last output before a hard crash even when the app is double-clicked with no console. If the executable directory is not writable (e.g. an all-users install under `Program Files`), the log goes to the per-user data directory instead (`%APPDATA%\Hodeia` on Windows, `~/.local/share/Hodeia` on Linux). Secrets never reach a log: every line goes through `LogRedact::apply` (`api_key=`, `key=`, `token=` values, `Bearer` and `x-api-key` headers become `***`), and at startup the earlier logs (`Hodeia*.log`, in both folders) are rewritten without them. The logs and `config.json`, which holds the API keys, are readable by the user only (0600 on Linux and macOS; on Windows the per-user folders are already private).
- **Console mirroring** — on Windows a `WIN32` GUI build has no console, so when launched from a shell the app attaches to the parent console (`WriteConsoleW`, UTF-8 code page) and mirrors `qDebug`/`qWarning` there; on Linux/macOS the standard terminal behavior is preserved.
- **llama.cpp log capture** — `llama_log_set` forwards ggml/llama **warnings and errors** into the same sink, so backend-load diagnostics (e.g. "failed to load ggml-cuda.dll") are visible without the model loader's INFO metadata dump. Continuation lines are kept only if the message they continue was kept. The mtmd (multimodal) logger is routed through the same filter (it would otherwise print its DEBUG trace, including the whole prompt, to stderr), and libcommon's own logger is limited to warnings. `common_init()` is deliberately not called, because it would replace this filtered callback.
- **Translation loading** — `loadTranslator` loads `i18n/hodeia_<lang>.qm`; changing the language in Settings reloads the translator and re-loads the QML module so all `qsTr()` calls re-evaluate.

---

## Key Design Decisions

| Decision                                     | Rationale                                                                                             |
| -------------------------------------------- | ----------------------------------------------------------------------------------------------------- |
| SQLite + sqlite-vec over dedicated vector DB | Minimal dependencies, single-file database, per-project isolation                                     |
| MuPDF over Poppler                           | Layout-aware structured text extraction with column segmentation                                      |
| Tesseract as fallback, not primary           | OCR is slow; most PDFs have extractable text layers                                                   |
| One combined llama.cpp build (flat set)      | CPU+CUDA+Vulkan built together by `deps/`, shared ggml-base ABI; runtime backend + CPU microarch selection |
| E5 multilingual embeddings                   | Strong cross-language retrieval without a separate embedding service                                  |
| Chunking at ~1500 chars                      | Balances embedding quality with context window efficiency                                             |
| Unloading models between pipelines           | GPU VRAM is the bottleneck; never hold chat + embedding models simultaneously                         |
| Numbered reference tags in RAG prompts       | Models invent author names / page numbers; tags are resolved to exact citations after generation     |
| OpenAlex as a side channel                   | Citations are public data; fetched async so they never block summarization/RAG                        |
| AGPL-3.0 + Qt (LGPL)                         | The Qt citation + third-party notices are in `NOTICE`                                                 |
