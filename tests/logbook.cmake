# Flies a lesson and looks for its line in the logbook.
#   cmake -DFLIGHT=flight_unlimited -DLOGBOOK=FILE -DOUT=PNG -P logbook.cmake
file(REMOVE ${LOGBOOK})
set(ENV{FU1995_LOGBOOK} ${LOGBOOK})
execute_process(COMMAND ${FLIGHT} --data none --headless --lesson 0 --no-demo --seconds 12
                        --out ${OUT} COMMAND_ERROR_IS_FATAL ANY)
file(READ ${LOGBOOK} book)
if(NOT book MATCHES ",8KCAB,[0-9]+[A-Z]*,,Flight lesson[.] [^,]*: scored [0-9.]+[.],0,,\n$")
    message(FATAL_ERROR "not in the logbook: ${book}")
endif()
