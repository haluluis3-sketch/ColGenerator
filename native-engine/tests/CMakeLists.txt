add_executable(colgen_contract_tests test_contracts.cpp)
target_link_libraries(colgen_contract_tests PRIVATE colgen_contracts)

if(MSVC)
    target_compile_options(colgen_contract_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_contract_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(NAME ColgenContractTests COMMAND colgen_contract_tests)