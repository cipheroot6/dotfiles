# Install into a private staging root; never write to the configured prefix.
file(REMOVE_RECURSE "${staging}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${staging}"
    "${CMAKE_COMMAND}" --install "${build_dir}" --config "${config}"
    RESULT_VARIABLE install_result)
if(NOT install_result EQUAL 0)
    message(FATAL_ERROR "Shader package installation failed: ${install_result}")
endif()
# One name=build-dir argument per generated package; the build dir is empty when staged.
string(REPLACE "," ";" generated "${generated}")
execute_process(COMMAND "${test_executable}" "${staging}${shader_dir}" ${generated}
    RESULT_VARIABLE test_result)
file(REMOVE_RECURSE "${staging}")
if(NOT test_result EQUAL 0)
    message(FATAL_ERROR "Installed shader package test failed: ${test_result}")
endif()
