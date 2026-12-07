if(NOT DEFINED DPL_CREATOR OR NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "DPL_CREATOR and WORK_DIR are required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/project")
file(WRITE "${WORK_DIR}/project/hello.txt" "hello from DPLCreator\n")
file(WRITE "${WORK_DIR}/existing.dpl" "KEEP_OLD_RESULT")

# A malformed configuration must fail and must not damage the previous output.
file(WRITE "${WORK_DIR}/bad.json" "{ invalid json }")
execute_process(
    COMMAND "${DPL_CREATOR}" -p "${WORK_DIR}/project" -c "${WORK_DIR}/bad.json"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE bad_result
    OUTPUT_QUIET ERROR_QUIET)
if(bad_result EQUAL 0)
    message(FATAL_ERROR "DPLCreator accepted malformed JSON")
endif()
file(READ "${WORK_DIR}/existing.dpl" preserved)
if(NOT preserved STREQUAL "KEEP_OLD_RESULT")
    message(FATAL_ERROR "Malformed configuration damaged the previous output")
endif()

# Duplicate JSON keys are ambiguous and must be rejected before publication.
file(WRITE "${WORK_DIR}/duplicate.json"
    "{\"general\":{\"output\":\"${WORK_DIR}/existing.dpl\"},\"general\":{\"output\":\"${WORK_DIR}/other.dpl\"},\"include\":{\"patterns\":[\"**/*.txt\"]}}")
execute_process(
    COMMAND "${DPL_CREATOR}" -p "${WORK_DIR}/project" -c "${WORK_DIR}/duplicate.json"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE duplicate_result
    OUTPUT_QUIET ERROR_QUIET)
if(duplicate_result EQUAL 0)
    message(FATAL_ERROR "DPLCreator accepted duplicate JSON keys")
endif()
file(READ "${WORK_DIR}/existing.dpl" preserved_after_duplicate)
if(NOT preserved_after_duplicate STREQUAL "KEEP_OLD_RESULT")
    message(FATAL_ERROR "Duplicate-key configuration damaged the previous output")
endif()

# A valid configuration must generate a complete DPL file.
file(WRITE "${WORK_DIR}/good.json"
    "{\"general\":{\"output\":\"${WORK_DIR}/generated.dpl\"},\"include\":{\"patterns\":[\"**/*.txt\"]}}")
execute_process(
    COMMAND "${DPL_CREATOR}" -p "${WORK_DIR}/project" -c "${WORK_DIR}/good.json"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE good_result
    OUTPUT_VARIABLE good_output ERROR_VARIABLE good_error)
if(NOT good_result EQUAL 0)
    message(FATAL_ERROR "DPLCreator failed valid generation: ${good_output}${good_error}")
endif()
if(NOT EXISTS "${WORK_DIR}/generated.dpl")
    message(FATAL_ERROR "DPLCreator did not publish the output file")
endif()
file(READ "${WORK_DIR}/generated.dpl" generated)
if(NOT generated MATCHES "hello from DPLCreator")
    message(FATAL_ERROR "Generated DPL does not contain the source file contents")
endif()

# An empty output name is invalid and must not create a file.
file(WRITE "${WORK_DIR}/empty-output.json"
    "{\"general\":{\"output\":\"\"},\"include\":{\"patterns\":[\"**/*.txt\"]}}")
execute_process(
    COMMAND "${DPL_CREATOR}" -p "${WORK_DIR}/project" -c "${WORK_DIR}/empty-output.json"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE empty_result
    OUTPUT_QUIET ERROR_QUIET)
if(empty_result EQUAL 0)
    message(FATAL_ERROR "DPLCreator accepted an empty output path")
endif()

message(STATUS "DPLCreator integration checks passed")
