# Before the title installs its input bindings, select its own wheel layout
# for player 1 when the enabled host wheel is connected. Keep the saved profile.
function(mm3_apply_wheel_layout source_variable)
    set(content "${${source_variable}}")
    set(saved_layout [=[    MEM8(esi + 0x8B9) = LO8(ecx);
    eax = MEM32(eax + edi * 4 + 0x194);]=])
    set(wheel_layout [=[    MEM8(esi + 0x8B9) = LO8(ecx);
    eax = MEM32(eax + edi * 4 + 0x194);
    if (edi == 0 && xbox_InputWheelConnected(0))
        eax = 2; /* Original Configuration C. */]=])

    string(FIND "${content}" "\r\n" crlf)
    if(NOT crlf LESS 0)
        string(REPLACE "\n" "\r\n" saved_layout "${saved_layout}")
        string(REPLACE "\n" "\r\n" wheel_layout "${wheel_layout}")
    endif()
    string(FIND "${content}" "void sub_001F47E4(void)" owner)
    string(FIND "${content}" "loc_001F47EC:" layout_label)
    string(FIND "${content}" "loc_001F4808:" next_label)
    string(FIND "${content}" "${saved_layout}" layout_read)
    string(FIND "${content}" "${saved_layout}" last_layout_read REVERSE)
    if(owner LESS 0 OR layout_label LESS owner OR layout_read LESS layout_label
            OR next_label LESS layout_read OR NOT layout_read EQUAL last_layout_read)
        message(FATAL_ERROR "MM3 racing wheel: native controller layout read changed or was duplicated")
    endif()
    string(REPLACE "${saved_layout}" "${wheel_layout}" content "${content}")
    set(${source_variable} "#include \"xinput_xbox.h\"\n${content}" PARENT_SCOPE)
endfunction()

# Native player update 2203E5 enables the thumbstick steering assist on the
# car (car+8C). In 1CCA1C that assist uses a speed-dependent reduced lock,
# ramping up to another steering angle while the stick is held past 90%,
# and optionally limits the steering rate. The native unassisted path
# already maps input directly to wheel angle. Use it for the primary player
# only while a host wheel is connected, re-evaluating on every update.
function(mm3_apply_wheel_steering source_variable)
    set(content "${${source_variable}}")
    set(stock_steering [=[loc_002204B8: ;
    MEM8(eax + 0x8C) = 1;]=])
    set(wheel_steering [=[loc_002204B8: ;
    MEM8(eax + 0x8C) = !(mm3_is_primary_player(ebx) && xbox_InputWheelConnected(0));]=])
    string(FIND "${content}" "\r\n" crlf)
    if(NOT crlf LESS 0)
        string(REPLACE "\n" "\r\n" stock_steering "${stock_steering}")
        string(REPLACE "\n" "\r\n" wheel_steering "${wheel_steering}")
    endif()
    string(FIND "${content}" "void sub_002203E5_original(void)" owner)
    string(FIND "${content}" "loc_002204AF:" unassisted_label)
    string(FIND "${content}" "${stock_steering}" assist_write)
    string(FIND "${content}" "${stock_steering}" last_assist_write REVERSE)
    string(FIND "${content}" "loc_002204BF:" next_label)
    if(owner LESS 0 OR unassisted_label LESS owner OR assist_write LESS unassisted_label
            OR next_label LESS assist_write OR NOT assist_write EQUAL last_assist_write)
        message(FATAL_ERROR "MM3 racing wheel: native steering assist assignment changed or was duplicated")
    endif()
    string(REPLACE "${stock_steering}" "${wheel_steering}" content "${content}")
    set(${source_variable} "#include \"xinput_xbox.h\"\n#include <stdint.h>\nextern int mm3_is_primary_player(uint32_t player);\n${content}" PARENT_SCOPE)
endfunction()
