# tools/gen_dev_suffix.cmake — build-time dev-identity refresh, run on
# EVERY build by the lv_dev_identity target (see the dev-identity block in
# CMakeLists.txt). The verdict used to be computed at configure time only,
# so a commit without a re-configure left every tree stamping the stale
# -dev-<sha>. Recomputing it here means commit + plain rebuild is enough.
#
# Invoked as:
#   cmake -DSRC_DIR=<src> -DVERSION=<ver> -DGIT_EXECUTABLE=<git-or-NOTFOUND>
#         -DCACHE_SUFFIX=<LV_DEV_SUFFIX cache value> -DOUT=<header>
#         [-DRC_IN=<template> -DRC_OUT=<rc> -DRC_FILEVERSION=a,b,c,0]
#         -P tools/gen_dev_suffix.cmake
#
# Precedence is exactly the old configure-time block: a tree with a working
# git self-identifies — the suffix is empty ONLY at a commit whose subject
# starts "Version <ver>. " on a clean tracked tree (a release cut), else
# "-dev-<shortsha>" — and a checkout without .git (a git-archive sync copy,
# an extracted package) cannot and falls back to CACHE_SUFFIX.

set(lv_suffix "${CACHE_SUFFIX}")
if(GIT_EXECUTABLE AND EXISTS "${SRC_DIR}/.git")
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --short=7 HEAD
        WORKING_DIRECTORY ${SRC_DIR}
        OUTPUT_VARIABLE lv_sha OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND ${GIT_EXECUTABLE} status --porcelain --untracked-files=no
        WORKING_DIRECTORY ${SRC_DIR}
        OUTPUT_VARIABLE lv_dirty OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND ${GIT_EXECUTABLE} log -1 --format=%s
        WORKING_DIRECTORY ${SRC_DIR}
        OUTPUT_VARIABLE lv_subject OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT lv_sha STREQUAL "" AND (NOT lv_dirty STREQUAL ""
            OR NOT lv_subject MATCHES "^Version ${VERSION}\\. "))
        set(lv_suffix "-dev-${lv_sha}")
    else()
        set(lv_suffix "")
    endif()
endif()

get_filename_component(lv_out_dir "${OUT}" DIRECTORY)
file(MAKE_DIRECTORY "${lv_out_dir}")

# Write-on-change: the stamp only churns when the verdict changes, so an
# ordinary rebuild costs one cmake -P and zero recompiles. common.h pulls
# the header in via __has_include; hand-compiled TUs without it on the
# include path keep the empty-suffix fallback.
set(lv_content "/* generated at build time by tools/gen_dev_suffix.cmake — do not edit, do not commit */
#ifndef LV_DEV_SUFFIX_H
#define LV_DEV_SUFFIX_H
#define LV_DEV_SUFFIX \"${lv_suffix}\"
#endif
")
set(lv_old "")
if(EXISTS "${OUT}")
    file(READ "${OUT}" lv_old)
endif()
if(NOT lv_content STREQUAL lv_old)
    file(WRITE "${OUT}" "${lv_content}")
endif()

# The Windows PE version resource rides the same fresh verdict (the old
# configure_file stamped it at configure time only). Same write-on-change
# rule so the resource never forces a gratuitous relink.
if(DEFINED RC_IN AND DEFINED RC_OUT)
    file(READ "${RC_IN}" lv_rc)
    string(REPLACE "@LV_FILEVERSION@" "${RC_FILEVERSION}" lv_rc "${lv_rc}")
    string(REPLACE "@LV_BUILD_ID@" "${VERSION}${lv_suffix}" lv_rc "${lv_rc}")
    set(lv_rc_old "")
    if(EXISTS "${RC_OUT}")
        file(READ "${RC_OUT}" lv_rc_old)
    endif()
    if(NOT lv_rc STREQUAL lv_rc_old)
        file(WRITE "${RC_OUT}" "${lv_rc}")
    endif()
endif()
