if(NOT DEFINED SOURCE_DIR OR NOT DEFINED BUILD_DIR)
    message(FATAL_ERROR "SOURCE_DIR and BUILD_DIR must be defined")
endif()

function(atomic_copy_file src_file dst_file)
    if(NOT EXISTS "${src_file}")
        message(FATAL_ERROR "Missing build artifact: ${src_file}")
    endif()
    get_filename_component(dst_dir "${dst_file}" DIRECTORY)
    file(MAKE_DIRECTORY "${dst_dir}")
    set(tmp_file "${dst_file}.tmp")
    file(REMOVE "${tmp_file}")
    file(COPY_FILE "${src_file}" "${tmp_file}")
    file(RENAME "${tmp_file}" "${dst_file}")
endfunction()

atomic_copy_file(
    "${BUILD_DIR}/config-app/dynamic-island-config-app"
    "${SOURCE_DIR}/dynamic-island-config-app"
)

set(src_module_dir "${BUILD_DIR}/IslandBackend")
set(dst_module_dir "${SOURCE_DIR}/IslandBackend")
if(NOT EXISTS "${src_module_dir}")
    message(FATAL_ERROR "Missing build QML module directory: ${src_module_dir}")
endif()

file(MAKE_DIRECTORY "${dst_module_dir}")
file(GLOB src_entries LIST_DIRECTORIES false RELATIVE "${src_module_dir}" "${src_module_dir}/*")
foreach(entry IN LISTS src_entries)
    if(entry MATCHES "\\.(tmp)$")
        continue()
    endif()
    atomic_copy_file("${src_module_dir}/${entry}" "${dst_module_dir}/${entry}")
endforeach()

message(STATUS "Atomically synced IslandBackend/ and dynamic-island-config-app")
