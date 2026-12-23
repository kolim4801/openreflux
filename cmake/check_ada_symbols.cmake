file(GLOB ada_objects "${OBJECT_DIR}/*.o")
if(NOT ada_objects)
    message(FATAL_ERROR "No Ada objects found in ${OBJECT_DIR}")
endif()

foreach(object IN LISTS ada_objects)
    execute_process(
        COMMAND "${NM}" -u -P "${object}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE symbols
        ERROR_VARIABLE diagnostic
    )
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "nm failed for ${object}\n${diagnostic}")
    endif()
    string(REGEX MATCHALL
        "(^|\n)_?(malloc|free|__gnat_malloc|__gnat_free|[^ \t\n]*secondary_stack[^ \t\n]*|_Unwind_[^ \t\n]*|__gnat_rcheck[^ \t\n]*)[ \t]+[Uwv]"
        forbidden "${symbols}")
    if(forbidden)
        message(FATAL_ERROR "Forbidden undefined references in ${object}\n${forbidden}")
    endif()
endforeach()
