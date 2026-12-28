# What is around the analog decoder (which is layered/), spectrum and combiner: one list for the native build and the web one.
set(KEPYUR_DSP_SOURCES)
foreach(f clicks antenna_weights carrier_reading spectrum snapshot combine dc_restore stabilize log)
  list(APPEND KEPYUR_DSP_SOURCES ${CMAKE_CURRENT_LIST_DIR}/${f}.cpp)
endforeach()
list(APPEND KEPYUR_DSP_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../layered/analog_decoder.cpp)  # (with layered/module.cmake)
