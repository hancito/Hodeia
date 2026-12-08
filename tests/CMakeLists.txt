# ---------------------------------------------------------------------------
# tests/CMakeLists.txt — one QtTest executable per tested unit, linked
# against HodeiaEngine (the app's business logic, without the QML UI).
# ---------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Test)

function(hodeia_add_test name)
  qt_add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE HodeiaEngine Qt6::Test Qt6::Network Qt6::Gui)
  add_test(NAME ${name} COMMAND ${name})
  if(WIN32)
    # The offscreen platform has no fonts on Windows (no text in the generated
    # PDFs).  The plugins are Qt's: the app's may not be deployed here.
    set_tests_properties(${name} PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms")
  else()
    # No display needed: QtTest's offscreen platform for any Gui code.
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
  # Windows has no rpath: copy the DLLs the test links (Qt6Test.dll... —
  # windeployqt only ships the app's) next to it, so it runs from ctest
  # and on its own.  COMMAND_EXPAND_LISTS: one argument per DLL.
  if(WIN32)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:${name}> $<TARGET_FILE_DIR:${name}>
        COMMAND_EXPAND_LISTS)
    # llama.cpp is linked by .lib path, not by imported target:
    # TARGET_RUNTIME_DLLS does not list its DLLs.
    foreach(_dll llama llama-common mtmd ggml ggml-base)
      if(EXISTS "${_LLAMA_BASE}/${_dll}.dll")
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${_LLAMA_BASE}/${_dll}.dll $<TARGET_FILE_DIR:${name}>)
      endif()
    endforeach()
  endif()
  # SqliteDb::open() loads the sqlite-vec extension from the executable's
  # folder, as for the app.
  if(EXISTS "${_SQLITEVEC_LIB}")
    if(WIN32)
      set(_vec0 vec0.dll)
    else()
      set(_vec0 vec0.so)
    endif()
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_SQLITEVEC_LIB} $<TARGET_FILE_DIR:${name}>/${_vec0})
  endif()
endfunction()

hodeia_add_test(tst_anthropicapi)
hodeia_add_test(tst_chatbackend)
hodeia_add_test(tst_summaryformat)
hodeia_add_test(tst_logrotation)
hodeia_add_test(tst_conversationformat)
# Reads the exported PDF back with MuPDF.
target_include_directories(tst_conversationformat PRIVATE
    ${EXTERNAL_INC} ${MUPDF_INC})
target_link_libraries(tst_conversationformat PRIVATE ${MUPDF_LIB_TARGETS})
hodeia_add_test(tst_metadataresolver)
hodeia_add_test(tst_citationformat)
hodeia_add_test(tst_updatechecker)
hodeia_add_test(tst_cudadevices)
hodeia_add_test(tst_filedownloader)
hodeia_add_test(tst_modeldownloader)
hodeia_add_test(tst_updateinstaller)
hodeia_add_test(tst_openalex)
hodeia_add_test(tst_retriever)
hodeia_add_test(tst_querypromptbuilder)
hodeia_add_test(tst_summarypromptbuilder)
hodeia_add_test(tst_prompts)
hodeia_add_test(tst_sqlitedb)
hodeia_add_test(tst_projectstore)
hodeia_add_test(tst_projectmemory)
hodeia_add_test(tst_database)
hodeia_add_test(tst_libraryrepository)
hodeia_add_test(tst_ingestionpipeline)
hodeia_add_test(tst_pdfextractor)
# The OCR fallback reads tessdata/ next to the executable, as for the app.
add_custom_command(TARGET tst_pdfextractor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        ${CMAKE_SOURCE_DIR}/Resources/tessdata $<TARGET_FILE_DIR:tst_pdfextractor>/tessdata)
hodeia_add_test(tst_conversationrepository)
hodeia_add_test(tst_citationrepository)
hodeia_add_test(tst_systemmemory)
hodeia_add_test(tst_mcpserver)
hodeia_add_test(tst_zoterolocator)
hodeia_add_test(tst_zoterosqlitesource)
hodeia_add_test(tst_zoterorepository)
hodeia_add_test(tst_zoterosync)
hodeia_add_test(tst_zoterocollectionmodel)

# End to end: runs the Hodeia executable itself with --mcp.
hodeia_add_test(tst_mcpstdio)
target_compile_definitions(tst_mcpstdio PRIVATE
    HODEIA_EXE="$<TARGET_FILE:Hodeia>")
add_dependencies(tst_mcpstdio Hodeia)

hodeia_add_test(tst_mcplibrary)
# ggml_backend_load_all() looks next to the executable and in the current
# folder: run from Hodeia's folder, where the ggml backends are deployed.
set_tests_properties(tst_mcplibrary PROPERTIES
    WORKING_DIRECTORY $<TARGET_FILE_DIR:Hodeia>)
add_dependencies(tst_mcplibrary Hodeia)
# The bundled E5 model (Git LFS) for the search test; skipped if absent.
target_compile_definitions(tst_mcplibrary PRIVATE
    HODEIA_E5_MODEL="${CMAKE_SOURCE_DIR}/Resources/Models/Embedders/multilingual-e5-small-q8_0.gguf")

hodeia_add_test(tst_reindexer)
set_tests_properties(tst_reindexer PROPERTIES
    WORKING_DIRECTORY $<TARGET_FILE_DIR:Hodeia>)
add_dependencies(tst_reindexer Hodeia)
target_compile_definitions(tst_reindexer PRIVATE
    HODEIA_E5_MODEL="${CMAKE_SOURCE_DIR}/Resources/Models/Embedders/multilingual-e5-small-q8_0.gguf")

# A real summary with a chat model, only when HODEIA_SUMMARY_MODEL is set.
hodeia_add_test(tst_localsummary)
set_tests_properties(tst_localsummary PROPERTIES
    WORKING_DIRECTORY $<TARGET_FILE_DIR:Hodeia>)
add_dependencies(tst_localsummary Hodeia)

hodeia_add_test(tst_embedding)
set_tests_properties(tst_embedding PROPERTIES
    WORKING_DIRECTORY $<TARGET_FILE_DIR:Hodeia>)
add_dependencies(tst_embedding Hodeia)
target_compile_definitions(tst_embedding PRIVATE
    HODEIA_E5_MODEL="${CMAKE_SOURCE_DIR}/Resources/Models/Embedders/multilingual-e5-small-q8_0.gguf")

# The agent connectors and the Agent backend, against fake agents (no
# Claude, no network): one fake per protocol.
foreach(_fake fake_acp_agent fake_claude fake_codex)
  qt_add_executable(${_fake} ${_fake}.cpp)
  target_link_libraries(${_fake} PRIVATE Qt6::Core)
endforeach()
hodeia_add_test(tst_agents)
add_dependencies(tst_agents fake_acp_agent fake_claude fake_codex)
target_compile_definitions(tst_agents PRIVATE
    FAKE_ACP_AGENT="$<TARGET_FILE:fake_acp_agent>"
    FAKE_CLAUDE="$<TARGET_FILE:fake_claude>"
    FAKE_CODEX="$<TARGET_FILE:fake_codex>"
    CMAKE_PROGRAM="${CMAKE_COMMAND}")
hodeia_add_test(tst_agentchat)
add_dependencies(tst_agentchat fake_claude fake_acp_agent)
target_compile_definitions(tst_agentchat PRIVATE
    FAKE_ACP_AGENT="$<TARGET_FILE:fake_acp_agent>"
    FAKE_CLAUDE="$<TARGET_FILE:fake_claude>")
