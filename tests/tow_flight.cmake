# Puts the flight in FLIGHTS into a copy of AREA, as its tow plane's: the glider
# starts behind it, and the viewer shows it.
file(GLOB files ${FLIGHTS}/madeup-*.rec)
list(LENGTH files count)
if(NOT count EQUAL 1)
    message(FATAL_ERROR "expected one flight in ${FLIGHTS}, found ${count}")
endif()
file(REMOVE_RECURSE ${WORK})
file(COPY ${AREA}/ DESTINATION ${WORK}/areas/madeup)
set(glider ${FLIGHT} --data none --headless --areas ${WORK}/areas --area madeup --aircraft grob
           --engine simple --start runway --seconds 3 --out ${WORK}/glider.png)
execute_process(COMMAND ${glider} OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE failed)
if(NOT failed OR NOT said MATCHES "no tow plane's flight")
    message(FATAL_ERROR "no word about the missing tow plane:\n${said}")
endif()
file(COPY_FILE ${files} ${WORK}/areas/madeup/towplane.rec)
execute_process(COMMAND ${glider} OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE failed)
if(failed OR NOT said MATCHES "behind the tow plane")
    message(FATAL_ERROR "the glider has no tow plane:\n${said}")
endif()
execute_process(COMMAND ${VIEWER} --headless --areas ${WORK}/areas --replay madeup-towplane.rec
                        --out ${WORK}/viewer.png
                OUTPUT_VARIABLE said ERROR_VARIABLE said RESULT_VARIABLE failed)
if(failed OR NOT said MATCHES "madeup-towplane.rec at")
    message(FATAL_ERROR "the viewer didn't play the tow plane's flight:\n${said}")
endif()
