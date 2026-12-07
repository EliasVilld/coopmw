# Command line tool of the host: controls the server running on this computer

openmw_add_executable(tes3mp-host-cli main.cpp local.cpp local.hpp runserver.cpp runserver.hpp)

target_link_libraries(tes3mp-host-cli
    Boost::program_options
    components
)

if (WIN32)
    target_sources(tes3mp-host-cli PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
    install(TARGETS tes3mp-host-cli RUNTIME DESTINATION ".")
endif()

if (UNIX AND NOT APPLE)
    target_link_libraries(tes3mp-host-cli ${CMAKE_THREAD_LIBS_INIT})
endif()
