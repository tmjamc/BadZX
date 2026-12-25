# Runs quick.txt and compares its screens with quick_expected.txt. The target quick_check calls it:
#   cmake -DRUNNER=<test_runner> -DRESOURCES=<src/resources> -DOUTPUT=<folder for the screens> -P quick_check.cmake

cmake_minimum_required(VERSION 3.28)

file(REMOVE_RECURSE "${OUTPUT}")
execute_process(COMMAND "${RUNNER}" "${CMAKE_CURRENT_LIST_DIR}/quick.txt" "${RESOURCES}" "${OUTPUT}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The test runner failed: ${result}")
endif()

# The same format as quick_expected.txt: after a change that must alter the screens, copy this file over it
set(screens "")
file(GLOB files RELATIVE "${OUTPUT}" "${OUTPUT}/*.png")
list(SORT files)
foreach(file_name IN LISTS files)
    file(SHA256 "${OUTPUT}/${file_name}" hash)
    string(APPEND screens "${hash}  ${file_name}\n")
endforeach()
file(WRITE "${OUTPUT}/quick_expected.txt" "${screens}")

file(READ "${CMAKE_CURRENT_LIST_DIR}/quick_expected.txt" expected)
string(REPLACE "\r" "" expected "${expected}")
if(NOT screens STREQUAL expected)
    message(FATAL_ERROR "The screens in ${OUTPUT} are not the expected ones.\nExpected:\n${expected}\nNow:\n${screens}")
endif()

message(STATUS "Quick check: every screen is the expected one")
