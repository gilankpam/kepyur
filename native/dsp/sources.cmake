# The analog decoder, spectrum and combiner: one list for the native build and the web one.
set(KEPYUR_DSP_SOURCES)
foreach(f video demod clicks acquire antenna_weights half_demod torn_lines noise_filter discriminator even_fir carrier_track carrier_lines carrier_strength carrier_reading burst_lock colour_reference colour_cells carrier_span channel_filter deinterlace field_rhythm filter_colour fold line_draw
          line_hold line_separator picture_filters ridge sync_levels vert_sync spectrum snapshot combine dc_restore stabilize log)
  list(APPEND KEPYUR_DSP_SOURCES ${CMAKE_CURRENT_LIST_DIR}/${f}.cpp)
endforeach()
list(APPEND KEPYUR_DSP_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../layered/analog_decoder.cpp)  # (with layered/module.cmake)
