# Windows: the recompiled code compiled by clang, the rest by MSVC (MM3_GAME_CLANG in CMakeLists.txt). Both make the
# same kind of object file, for the same linker and the same runtime library.
string(REGEX REPLACE "^(..)(..)$" "\\1.\\2" mm3_msvc "${MSVC_VERSION}")      # 1944: 19.44
set(mm3_clang_flags --target=x86_64-pc-windows-msvc "-fms-compatibility-version=${mm3_msvc}"
    -fms-runtime-lib=dll -fms-omit-default-lib -fno-ms-tls-guards -std=gnu11 -O2 -DNDEBUG -DMM3_GEN_FAST=1 -D_CRT_SECURE_NO_WARNINGS
    -gcodeview -gline-tables-only -w
    # As in the Linux build (CMakeLists.txt): what the title's code counts on, and the two switches its registers need.
    -fwrapv -fno-strict-aliasing -ffp-contract=off -mllvm -fixup-byte-word-insts=0 -Xclang -no-enable-noundef-analysis)
if(MM3_SAMPLE_PROFILE)
    list(APPEND mm3_clang_flags "-fprofile-sample-use=${MM3_SAMPLE_PROFILE}" -mllvm -sample-profile-use-profi)
endif()
set(mm3_clang_sources "")
foreach(source IN LISTS RECOMP_GEN_SOURCES)
    # Not the dispatch table and the unresolved-call stubs: they are only reached through pointers.
    if(source MATCHES "/fast_chunks/" OR source MATCHES "/mm3_gen_fast\\.c$")
        list(APPEND mm3_clang_sources "${source}")
    endif()
endforeach()
foreach(source IN LISTS mm3_clang_sources)
    get_filename_component(name "${source}" NAME_WE)
    set(object "${CMAKE_CURRENT_BINARY_DIR}/fast_objects/${name}.obj")
    set(own "")
    get_source_file_property(definitions "${source}" COMPILE_DEFINITIONS)
    if(definitions)
        foreach(definition IN LISTS definitions)
            list(APPEND own "-D${definition}")
        endforeach()
    endif()
    get_source_file_property(options "${source}" COMPILE_OPTIONS)
    if(options)
        foreach(option IN LISTS options)
            if(option MATCHES "^/FI(.+)$")
                list(APPEND own -include "${CMAKE_MATCH_1}")
            else()
                message(FATAL_ERROR "MM3GameClang.cmake: ${name} has an option for MSVC it cannot pass on: ${option}")
            endif()
        endforeach()
    endif()
    add_custom_command(OUTPUT "${object}"
        COMMAND "${MM3_GAME_CLANG}" ${mm3_clang_flags} ${own}
            "-D$<JOIN:$<TARGET_PROPERTY:${PROJECT_NAME},COMPILE_DEFINITIONS>,;-D>"
            "-I$<JOIN:$<TARGET_PROPERTY:${PROJECT_NAME},INCLUDE_DIRECTORIES>,;-I>"
            -MD -MF "${object}.d" -c "${source}" -o "${object}"
        DEPENDS "${source}" "${MM3_GAME_CLANG}" ${MM3_SAMPLE_PROFILE} DEPFILE "${object}.d"
        COMMENT "Recompiled code, clang: ${name}" COMMAND_EXPAND_LISTS VERBATIM)
    set_source_files_properties("${object}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    list(REMOVE_ITEM RECOMP_GEN_SOURCES "${source}")
    list(APPEND RECOMP_GEN_SOURCES "${object}")
endforeach()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fast_objects")
