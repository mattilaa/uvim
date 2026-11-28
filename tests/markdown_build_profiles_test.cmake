if(NOT DEFINED UVIM_CONFIG OR NOT DEFINED TEST_DIRECTORY)
    message(FATAL_ERROR "UVIM_CONFIG and TEST_DIRECTORY are required")
endif()

function(check_markdown_profile name expected)
    set(directory "${TEST_DIRECTORY}/${name}")
    execute_process(
        COMMAND "${UVIM_CONFIG}" ${ARGN} --build-dir "${directory}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT "${result}" STREQUAL "0")
        message(FATAL_ERROR "${name}: ${output}\n${error}")
    endif()
    file(READ "${directory}/uvim_config_cache.cmake" cache)
    file(READ "${directory}/uvim-config.conf" config)
    if(NOT cache MATCHES "set\\(UVIM_ENABLE_MARKDOWN_RENDER ${expected} CACHE BOOL"
       OR NOT config MATCHES "markdown_render=${expected}")
        message(FATAL_ERROR "${name}: expected rendered Markdown ${expected}")
    endif()
endfunction()

foreach(preset IN ITEMS vi-real vi-min minimal basic embedded)
    check_markdown_profile("${preset}" OFF --preset "${preset}")
endforeach()
check_markdown_profile(full ON --preset full)
check_markdown_profile(disabled OFF --preset full --disable markdown-render)
check_markdown_profile(custom ON --preset basic --enable markdown-render)
check_markdown_profile(imported ON --import "${TEST_DIRECTORY}/custom/uvim-config.conf")
