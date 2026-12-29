# Copyright (c) 2026 hors<horsicq@gmail.com>. SPDX-License-Identifier: MIT
# Exercise the GUI-subsystem executable with a pipe for stdout. A regression
# that opens a modal dialog must time out without touching the user's history.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../release_version.txt" version)
string(RANDOM LENGTH 10 run_id)
set(folder "${CMAKE_CURRENT_BINARY_DIR}/gui-version-${run_id}")
file(MAKE_DIRECTORY "${folder}")
set(settings "${folder}/die.ini")
set(ENV{CDIE_SETTINGS} "${settings}")
set(original "[File]\nSaveRecentFiles=true\n[cdie]\nRecentFiles=known.zip\\n\n")
file(WRITE "${settings}" "${original}")

foreach(option IN ITEMS --version -v)
    execute_process(COMMAND "${PROGRAM}" "${option}" WORKING_DIRECTORY "${folder}"
        TIMEOUT 10 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    file(READ "${settings}" current)
    if(NOT result STREQUAL "0" OR NOT output STREQUAL "Detect It Easy v${version}\n")
        message(FATAL_ERROR "${option} returned ${result} with stdout '${output}' and stderr '${error}'")
    endif()
    if(NOT current STREQUAL original)
        message(FATAL_ERROR "${option} changed the settings")
    endif()
endforeach()

file(REMOVE_RECURSE "${folder}")
