function(AddCoverage target)
  find_program(LCOV_PATH lcov REQUIRED)
  find_program(GENHTML_PATH genhtml REQUIRED)
  message("Add coverage to: " ${target})
  message(${LCOV_PATH})
  message("BIN DIR: " ${CMAKE_BINARY_DIR})
  message("SRC DIR: " ${CMAKE_CURRENT_SOURCE_DIR})
  add_custom_target(coverage
    COMMENT "Running coverage for ${target}..."
    COMMAND ${LCOV_PATH} -d . --zerocounters
    # Skip the full-length video suites: under a coverage-instrumented debug
    # build they take tens of minutes each and blow past the 1h CI deadline.
    # They already run in the release `test` job, and the pattern/video code
    # paths are still exercised by the faster unit tests.
    COMMAND $<TARGET_FILE:${target}> "--gtest_filter=-PatternVideoDetectionTests.*:VideoAnalysisTests.*"
    COMMAND ${LCOV_PATH} -d . --capture -o coverage.info --ignore-errors inconsistent,inconsistent,negative 
    COMMAND ${LCOV_PATH} -r coverage.info '/usr/*/**' '${VCPKG_INSTALLED_DIR}/*/**' '${CMAKE_CURRENT_SOURCE_DIR}/*/**'
                         -o filtered.info
    COMMAND ${GENHTML_PATH} -o coverage filtered.info --legend
    COMMAND rm -rf coverage.info filtered.info
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  )
endfunction()