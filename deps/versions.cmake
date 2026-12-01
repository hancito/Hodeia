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
set(MUPDF_TAG        1.28.7)
set(MUPDF_COMMIT     7f219ad862f17bb33eb1f4f716a8c03c1b588d9e)

set(TESSERACT_URL    https://github.com/tesseract-ocr/tesseract.git)
set(TESSERACT_TAG    5.5.5)
set(TESSERACT_COMMIT 4292f6890aa86ef64eba32090358f40f69dd6d28)

set(LEPTONICA_URL    https://github.com/DanBloomberg/leptonica.git)
set(LEPTONICA_TAG    1.87.0)
set(LEPTONICA_COMMIT 13275a278eb55b5746e33f95fbf5a2c8f604b3ab)

set(SQLITEVEC_URL    https://github.com/asg017/sqlite-vec.git)
set(SQLITEVEC_TAG    v0.1.10-alpha.4)
set(SQLITEVEC_COMMIT 04d28bd21773981e2d266bbf6aa4efbd011eb4f6)

# SQLite amalgamation: the year is part of the download URL, the SHA3-256 is
# listed on https://www.sqlite.org/download.html
set(SQLITE_VERSION   3.54.1)
set(SQLITE_YEAR      2026)
set(SQLITE_SHA3      92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30)
