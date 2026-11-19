# Joins two compile_commands.json files into one, for the editor: the main
# build's (the remotes) and the nested pico2_w build's (the console).
#   cmake -DIN1=a.json -DIN2=b.json -DOUT=merged/compile_commands.json -P merge_compile_commands.cmake
# ################## BEGIN AI-GENERATED CODE ##################
set(body "")
foreach(f IN ITEMS "${IN1}" "${IN2}")
    if(EXISTS "${f}")
        file(READ "${f}" text)
        string(STRIP "${text}" text)
        # Drop the outer [ ]: each file is one JSON array
        string(REGEX REPLACE "^\\[" "" text "${text}")
        string(REGEX REPLACE "\\]$" "" text "${text}")
        string(STRIP "${text}" text)
        if(NOT text STREQUAL "")
            if(body STREQUAL "")
                set(body "${text}")
            else()
                string(APPEND body ",\n${text}")
            endif()
        endif()
    endif()
endforeach()
file(WRITE "${OUT}.tmp" "[\n${body}\n]\n")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
# ################### END AI-GENERATED CODE ###################
