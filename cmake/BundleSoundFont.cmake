# Run on the finished, unsigned macOS application, before codesigning.
if(NOT APPLE)
    message(FATAL_ERROR "BundleSoundFont.cmake requires macOS")
endif()
if(NOT EXISTS "${STUDIO_APP}/Contents/MacOS/Studio")
    message(FATAL_ERROR "Set STUDIO_APP to the built Studio.app")
endif()
include(BundleUtilities)
# Homebrew's PCRE2 bottle may require a newer OS than GLib and Studio. Resolve
# its public ABI to our pinned source build, before copying/fixing the closure.
find_file(STUDIO_PCRE2_RUNTIME NAMES libpcre2-8.0.dylib
    PATHS ${SOUNDFONT_LIBRARY_DIRS} NO_DEFAULT_PATH REQUIRED)
find_file(STUDIO_SNDFILE_RUNTIME NAMES libsndfile.1.dylib
    PATHS ${SOUNDFONT_LIBRARY_DIRS} NO_DEFAULT_PATH REQUIRED)
function(gp_resolve_item_override context item exepath dirs result_var resolved_var)
    string(FIND "${item}" "${STUDIO_APP}/" inside_app)
    if(item MATCHES "libpcre2-8\\.[0-9.]*dylib$"
       AND NOT item MATCHES "^@(executable_path|loader_path)" AND NOT inside_app EQUAL 0)
        set(${result_var} "${STUDIO_PCRE2_RUNTIME}" PARENT_SCOPE)
        set(${resolved_var} 1 PARENT_SCOPE)
    endif()
    if(item MATCHES "libsndfile\\.[0-9.]*dylib$"
       AND NOT item MATCHES "^@(executable_path|loader_path)" AND NOT inside_app EQUAL 0)
        set(${result_var} "${STUDIO_SNDFILE_RUNTIME}" PARENT_SCOPE)
        set(${resolved_var} 1 PARENT_SCOPE)
    endif()
endfunction()
# Collect redistribution notices from the actual external closure before its
# install names are rewritten. Resolve opt symlinks to their versioned Cellar.
set(studio_executable "${STUDIO_APP}/Contents/MacOS/Studio")
get_prerequisites("${studio_executable}" studio_dependencies 1 1
    "${STUDIO_APP}/Contents/MacOS" "${SOUNDFONT_LIBRARY_DIRS}")
foreach(dependency IN LISTS studio_dependencies)
    gp_resolve_item("${studio_executable}" "${dependency}"
        "${STUDIO_APP}/Contents/MacOS" "${SOUNDFONT_LIBRARY_DIRS}" resolved_dependency)
    file(REAL_PATH "${resolved_dependency}" real_dependency)
    if(real_dependency MATCHES "^(.*/Cellar/([^/]+)/[^/]+)/")
        set(formula_root "${CMAKE_MATCH_1}")
        set(formula_name "${CMAKE_MATCH_2}")
        file(GLOB notices "${formula_root}/COPYING*" "${formula_root}/LICENSE*"
            "${formula_root}/LICENCE*" "${formula_root}/NOTICE*" "${formula_root}/AUTHORS*")
        if(NOT notices)
            message(FATAL_ERROR "Missing redistribution notices for ${real_dependency}")
        endif()
        file(COPY ${notices}
            DESTINATION "${STUDIO_APP}/Contents/Resources/Licenses/${formula_name}")
    endif()
endforeach()
fixup_bundle("${STUDIO_APP}" "" "${SOUNDFONT_LIBRARY_DIRS}")
get_filename_component(pcre_dir "${STUDIO_PCRE2_RUNTIME}" DIRECTORY)
file(MAKE_DIRECTORY "${STUDIO_APP}/Contents/Resources/Licenses")
file(COPY "${pcre_dir}/../share/doc/pcre2/LICENCE.md"
          "${pcre_dir}/../share/doc/pcre2/SLJIT-LICENSE.txt"
     DESTINATION "${STUDIO_APP}/Contents/Resources/Licenses")
get_filename_component(sndfile_dir "${STUDIO_SNDFILE_RUNTIME}" DIRECTORY)
file(COPY "${sndfile_dir}/../share/doc/libsndfile/"
     DESTINATION "${STUDIO_APP}/Contents/Resources/Licenses/libsndfile")
verify_app("${STUDIO_APP}")
