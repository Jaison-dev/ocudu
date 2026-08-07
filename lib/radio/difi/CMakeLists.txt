#
# Copyright 2021-2026 Software Radio Systems Limited
#
# By using this file, you agree to the terms and conditions set
# forth in the LICENSE file which can be found at the top level of
# the distribution.
#

set(SOURCES_DIFI
        radio_difi_context_packet.cpp
        radio_difi_data_packet.cpp)

add_library(ocudu_radio_difi STATIC ${SOURCES_DIFI})

target_link_libraries(ocudu_radio_difi fmt ocudulog ocudu_support)

add_to_exported_libs(ocudu_radio_difi)
