add_executable(colgen_contract_tests test_contracts.cpp)
target_link_libraries(colgen_contract_tests PRIVATE colgen_contracts)

add_executable(colgen_geom_reconstruction_tests test_geometry_reconstruction.cpp)
target_link_libraries(colgen_geom_reconstruction_tests PRIVATE colgen_contracts colgen_geom)

if(MSVC)
    target_compile_options(colgen_contract_tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(colgen_geom_reconstruction_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_contract_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(colgen_geom_reconstruction_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenContractTests COMMAND colgen_contract_tests)
add_test(NAME ColgenGeomReconstructionTests COMMAND colgen_geom_reconstruction_tests)
