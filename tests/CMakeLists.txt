add_executable(pzip-tests core.cpp)
target_link_libraries(pzip-tests PRIVATE pzipcore LibArchive::LibArchive)
add_test(NAME core COMMAND pzip-tests)
add_test(NAME cli COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/cli.sh" $<TARGET_FILE:pzip>)
