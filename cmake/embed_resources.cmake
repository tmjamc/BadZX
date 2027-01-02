# Writes a C file with the files listed in resources.rc, for the systems without Windows resources:
#   cmake -DRC_FILE=<resources.rc> -DOUTPUT=<file.c> -P embed_resources.cmake

cmake_minimum_required(VERSION 3.28)

get_filename_component(folder "${RC_FILE}" DIRECTORY)
file(STRINGS "${RC_FILE}" lines REGEX "^IDR_")

set(arrays "")
set(table "")
set(embedded_files "")

foreach(line IN LISTS lines)
    if(NOT line MATCHES "^(IDR_[A-Z0-9_]+) +([A-Z]+) +\"([^\"]+)\"")
        message(FATAL_ERROR "This line of ${RC_FILE} isn't understood: ${line}")
    endif()

    set(id "${CMAKE_MATCH_1}")
    set(type "${CMAKE_MATCH_2}")
    set(file_name "${CMAKE_MATCH_3}")
    string(MAKE_C_IDENTIFIER "${file_name}" name)

    # Some resources share the same file
    if(NOT file_name IN_LIST embedded_files)
        list(APPEND embedded_files "${file_name}")
        file(READ "${folder}/${file_name}" bytes HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
        string(APPEND arrays "static const uint8_t ${name}[] = {${bytes}};\n")
    endif()

    string(APPEND table "    { ${id}, \"${type}\", ${name}, sizeof(${name}) },\n")
endforeach()

file(WRITE "${OUTPUT}" "// Written by embed_resources.cmake

#include \"embedded_resources.h\"
#include \"resources.h\"

${arrays}
const Embedded_Resource Embedded_resources[] =
{
${table}};

const size_t Embedded_resources_count = sizeof(Embedded_resources) / sizeof(Embedded_resources[0]);
")
