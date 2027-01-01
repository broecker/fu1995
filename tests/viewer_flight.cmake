# Plays the flight in FLIGHTS with VIEWER, by its name alone, over the area in AREAS.
file(GLOB files RELATIVE ${FLIGHTS} ${FLIGHTS}/madeup-*.rec)
list(LENGTH files count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "expected one flight in ${FLIGHTS}, found ${count}")
endif()
execute_process(COMMAND ${VIEWER} --headless --areas ${AREAS} --replay ${files} --out ${OUT}
                OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE failed)
if(failed OR NOT said MATCHES "at the aircraft")
    message(FATAL_ERROR "the viewer didn't play ${files}:\n${said}")
endif()

# Over an area that isn't there, it says so.
file(COPY_FILE ${FLIGHTS}/${files} ${OUT}-elsewhere-1.rec)
execute_process(COMMAND ${VIEWER} --headless --areas ${AREAS} --replay ${OUT}-elsewhere-1.rec --out ${OUT}
                OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE failed)
if(NOT failed OR NOT said MATCHES "an area that isn't here")
    message(FATAL_ERROR "no word about the missing area:\n${said}")
endif()
