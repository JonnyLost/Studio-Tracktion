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
function(gp_resolve_item_override context item exepath dirs result_var resolved_var)
    string(FIND "${item}" "${STUDIO_APP}/" inside_app)
    if(item MATCHES "libpcre2-8\\.[0-9.]*dylib$"
       AND NOT item MATCHES "^@(executable_path|loader_path)" AND NOT inside_app EQUAL 0)
        set(${result_var} "${STUDIO_PCRE2_RUNTIME}" PARENT_SCOPE)
        set(${resolved_var} 1 PARENT_SCOPE)
    endif()
endfunction()
fixup_bundle("${STUDIO_APP}" "" "${SOUNDFONT_LIBRARY_DIRS}")
get_filename_component(pcre_dir "${STUDIO_PCRE2_RUNTIME}" DIRECTORY)
file(MAKE_DIRECTORY "${STUDIO_APP}/Contents/Resources/Licenses")
file(COPY "${pcre_dir}/../share/doc/pcre2/LICENCE.md"
          "${pcre_dir}/../share/doc/pcre2/SLJIT-LICENSE.txt"
     DESTINATION "${STUDIO_APP}/Contents/Resources/Licenses")
verify_app("${STUDIO_APP}")
