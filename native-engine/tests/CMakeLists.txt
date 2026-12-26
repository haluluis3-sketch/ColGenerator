add_executable(colgen_contract_tests test_contracts.cpp)
target_link_libraries(colgen_contract_tests PRIVATE colgen_contracts)

add_executable(colgen_geom_reconstruction_tests test_geometry_reconstruction.cpp)
target_link_libraries(colgen_geom_reconstruction_tests PRIVATE colgen_contracts colgen_geom)

add_executable(colgen_col_codec_tests test_col_codec.cpp)
target_link_libraries(colgen_col_codec_tests PRIVATE colgen_contracts colgen_col)

if(MSVC)
    target_compile_options(colgen_contract_tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(colgen_geom_reconstruction_tests PRIVATE /W4 /WX /permissive-)
    target_compile_options(colgen_col_codec_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_contract_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(colgen_geom_reconstruction_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(colgen_col_codec_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenContractTests COMMAND colgen_contract_tests)
add_test(NAME ColgenGeomReconstructionTests COMMAND colgen_geom_reconstruction_tests)
add_test(NAME ColgenColCodecTests COMMAND colgen_col_codec_tests)

add_executable(colgen_basic_collision_tests test_basic_collision_generator.cpp)
target_link_libraries(colgen_basic_collision_tests PRIVATE colgen_contracts colgen_geom colgen_col colgen_basic_col)

if(MSVC)
    target_compile_options(colgen_basic_collision_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_basic_collision_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenBasicCollisionTests COMMAND colgen_basic_collision_tests)


add_executable(colgen_structural_analysis_tests test_structural_analysis.cpp)
target_link_libraries(colgen_structural_analysis_tests PRIVATE
    colgen_contracts colgen_geom colgen_col colgen_spatial colgen_basic_col
)

if(MSVC)
    target_compile_options(colgen_structural_analysis_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_structural_analysis_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenStructuralAnalysisTests COMMAND colgen_structural_analysis_tests)

add_executable(colgen_dff_chunk_parser_tests test_dff_chunk_parser.cpp)
target_link_libraries(colgen_dff_chunk_parser_tests PRIVATE colgen_contracts colgen_dff)

if(MSVC)
    target_compile_options(colgen_dff_chunk_parser_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_dff_chunk_parser_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenDffChunkParserTests COMMAND colgen_dff_chunk_parser_tests)

add_executable(colgen_dff_geometry_decoder_tests test_dff_geometry_decoder.cpp)
target_link_libraries(colgen_dff_geometry_decoder_tests PRIVATE colgen_contracts colgen_dff)

if(MSVC)
    target_compile_options(colgen_dff_geometry_decoder_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_dff_geometry_decoder_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenDffGeometryDecoderTests COMMAND colgen_dff_geometry_decoder_tests)

add_executable(colgen_dff_document_model_tests test_dff_document_model.cpp)
target_link_libraries(colgen_dff_document_model_tests PRIVATE colgen_contracts colgen_dff)

if(MSVC)
    target_compile_options(colgen_dff_document_model_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_dff_document_model_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenDffDocumentModelTests COMMAND colgen_dff_document_model_tests)

add_executable(colgen_dff_collision_pipeline_tests test_dff_collision_pipeline.cpp)
target_link_libraries(colgen_dff_collision_pipeline_tests PRIVATE
    colgen_contracts colgen_dff_pipeline colgen_col
)

if(MSVC)
    target_compile_options(colgen_dff_collision_pipeline_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_dff_collision_pipeline_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenDffCollisionPipelineTests COMMAND colgen_dff_collision_pipeline_tests)

add_executable(colgen_geometry_lifecycle_tests test_geometry_lifecycle.cpp)
target_link_libraries(colgen_geometry_lifecycle_tests PRIVATE colgen_contracts colgen_geom)

if(MSVC)
    target_compile_options(colgen_geometry_lifecycle_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_geometry_lifecycle_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenGeometryLifecycleTests COMMAND colgen_geometry_lifecycle_tests)

add_executable(colgen_dff_geometry_intake_tests test_dff_geometry_intake.cpp)
target_link_libraries(colgen_dff_geometry_intake_tests PRIVATE colgen_contracts colgen_dff colgen_geom)

if(MSVC)
    target_compile_options(colgen_dff_geometry_intake_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_dff_geometry_intake_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenDffGeometryIntakeTests COMMAND colgen_dff_geometry_intake_tests)

add_executable(colgen_real_dff_regression_tests test_real_dff_regression.cpp)
target_link_libraries(colgen_real_dff_regression_tests PRIVATE
    colgen_contracts colgen_dff_pipeline colgen_col colgen_geom
)

if(MSVC)
    target_compile_options(colgen_real_dff_regression_tests PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(colgen_real_dff_regression_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME ColgenRealDffRegressionTests COMMAND colgen_real_dff_regression_tests)
set_tests_properties(ColgenRealDffRegressionTests PROPERTIES
    SKIP_RETURN_CODE 77
    LABELS "real-fixture;release-gate"
    ENVIRONMENT "COLGEN_VERIFICATION_REPORT=${CMAKE_BINARY_DIR}/real-dff-verification.json"
)
