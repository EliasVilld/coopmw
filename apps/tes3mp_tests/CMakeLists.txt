# Network protocol tests, registered for ctest.

include_directories(SYSTEM ${GTEST_INCLUDE_DIRS})

set(TES3MP_TESTS_SRC_FILES
    main.cpp

    config/testconfigfolder.cpp

    control/testbackup.cpp
    control/testcontrol.cpp

    packets/packettestutil.hpp
    packets/testboundedreads.cpp
    packets/testchangesource.cpp
    packets/testdatafilescomparison.cpp
    packets/testcoopchannel.cpp
    packets/testlistpackets.cpp
    packets/testmasterquery.cpp
    packets/testserverdetails.cpp
    packets/testrecordpacket.cpp
    packets/testrequiredmods.cpp
    packets/testsignin.cpp
)

source_group(apps\\tes3mp-tests FILES ${TES3MP_TESTS_SRC_FILES})

openmw_add_executable(tes3mp-tests ${TES3MP_TESTS_SRC_FILES})

target_link_libraries(tes3mp-tests
    GTest::GTest
    ${RakNet_LIBRARY}
    components
)

if (WIN32)
    target_sources(tes3mp-tests PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (UNIX AND NOT APPLE)
    target_link_libraries(tes3mp-tests ${CMAKE_THREAD_LIBS_INIT})
endif()

add_test(NAME tes3mp-tests COMMAND tes3mp-tests)
