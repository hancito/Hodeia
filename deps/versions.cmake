# ---------------------------------------------------------------------------
# versions.cmake — the only place where third-party versions are pinned.
#
# Git dependencies: tag + the commit it must resolve to (a moved tag is
# refused).  To update one:  git ls-remote <url> '<tag>' '<tag>^{}'
# (the ^{} line, when there is one, is the commit).
# ---------------------------------------------------------------------------

set(LLAMA_URL        https://github.com/ggml-org/llama.cpp.git)
set(LLAMA_TAG        v0.9.0)
set(LLAMA_COMMIT     cd959bae99ff4bed22bef2604f45241c09bbb8c8)

set(MUPDF_URL        https://github.com/ArtifexSoftware/mupdf.git)
set(MUPDF_TAG        1.28.6)
set(MUPDF_COMMIT     da5f5eb890d7b3fb76903160b5f7f48ba1301492)

set(TESSERACT_URL    https://github.com/tesseract-ocr/tesseract.git)
set(TESSERACT_TAG    5.5.4)
set(TESSERACT_COMMIT 7e548e6eff172f38f97664afe7f7ce40db36c8d6)

set(LEPTONICA_URL    https://github.com/DanBloomberg/leptonica.git)
set(LEPTONICA_TAG    1.87.0)
set(LEPTONICA_COMMIT 13275a278eb55b5746e33f95fbf5a2c8f604b3ab)

set(SQLITEVEC_URL    https://github.com/asg017/sqlite-vec.git)
set(SQLITEVEC_TAG    v0.1.10-alpha.4)
set(SQLITEVEC_COMMIT 04d28bd21773981e2d266bbf6aa4efbd011eb4f6)

# SQLite amalgamation: the year is part of the download URL, the SHA3-256 is
# listed on https://www.sqlite.org/download.html
set(SQLITE_VERSION   3.53.2)
set(SQLITE_YEAR      2026)
set(SQLITE_SHA3      81142986038e18f96c4a54e1a72562ae17e502a916f2a7701eff43388cbf1a40)
