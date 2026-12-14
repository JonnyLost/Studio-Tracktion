# Homebrew resolves COPYING symlinks before installing metafiles. For example,
# GLib 2.88.3's COPYING -> LICENSES/LGPL-2.1-or-later.txt becomes a root SPDX
# filename in the bottle, rather than a file named COPYING.
function(studio_copy_dependency_notices formula_root destination)
    file(GLOB notices "${formula_root}/COPYING*" "${formula_root}/COPYRIGHT*"
        "${formula_root}/LICENSE*" "${formula_root}/LICENCE*"
        "${formula_root}/NOTICE*" "${formula_root}/AUTHORS*"
        "${formula_root}/LGPL*.txt" "${formula_root}/GPL*.txt"
        "${formula_root}/copyright" "${formula_root}/license*"
        "${formula_root}/share/licenses/*")
    if(NOT notices)
        message(FATAL_ERROR "Missing redistribution notices for ${formula_root}")
    endif()
    file(COPY ${notices} DESTINATION "${destination}")
endfunction()
