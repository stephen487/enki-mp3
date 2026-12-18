cmake_minimum_required(VERSION 3.20)
project(enki_mp3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(enki_mp3
  src/encoder.cpp
  src/frame_writer.cpp
  src/huffman_tables.cpp
  src/hybrid.cpp
  src/huffman_writer.cpp
  src/layer3_frame.cpp
  src/quantiser.cpp
  src/polyphase.cpp
)
target_include_directories(enki_mp3 PUBLIC include)
target_include_directories(enki_mp3 PRIVATE src)

add_executable(enki_mp3_cli tools/enki_mp3_cli.cpp)
target_link_libraries(enki_mp3_cli PRIVATE enki_mp3)

enable_testing()

add_executable(test_bitstream tests/test_bitstream.cpp)
target_link_libraries(test_bitstream PRIVATE enki_mp3)
add_test(NAME bitstream COMMAND test_bitstream)

add_executable(decode_mf tests/decode_mf.cpp)
target_link_libraries(decode_mf PRIVATE mfplat mfreadwrite mfuuid propsys)

add_executable(table_proof tests/table_proof.cpp)
target_include_directories(table_proof PRIVATE src)
target_link_libraries(table_proof PRIVATE enki_mp3)
# The table proof writes its probe streams here; create it so a fresh clone passes.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/mp3_tests")
add_test(NAME table_proof COMMAND table_proof "${CMAKE_BINARY_DIR}/mp3_tests" "$<TARGET_FILE:decode_mf>")

add_executable(table_roundtrip tests/table_roundtrip.cpp)
target_include_directories(table_roundtrip PRIVATE tests)
add_test(NAME table_roundtrip COMMAND table_roundtrip)

add_executable(hybrid_proof tests/hybrid_proof.cpp)
target_include_directories(hybrid_proof PRIVATE src)
target_link_libraries(hybrid_proof PRIVATE enki_mp3)
add_test(NAME hybrid_proof COMMAND hybrid_proof)

add_executable(huffman_proof tests/huffman_proof.cpp)
target_include_directories(huffman_proof PRIVATE src)
target_link_libraries(huffman_proof PRIVATE enki_mp3)
add_test(NAME huffman_proof COMMAND huffman_proof)

add_executable(quant_proof tests/quant_proof.cpp)
target_include_directories(quant_proof PRIVATE src)
target_link_libraries(quant_proof PRIVATE enki_mp3)
add_test(NAME quant_proof COMMAND quant_proof)

# Round 7: forced non-zero scalefactors through the frame writer, decoded by minimp3 (closes the M3 gap).
add_executable(sf_proof tests/sf_proof.cpp)
target_include_directories(sf_proof PRIVATE src)
target_link_libraries(sf_proof PRIVATE enki_mp3)
add_test(NAME sf_proof COMMAND sf_proof)

add_executable(window_measure tests/window_measure.cpp)

add_executable(polyphase_proof tests/polyphase_proof.cpp)
target_include_directories(polyphase_proof PRIVATE src)
target_link_libraries(polyphase_proof PRIVATE enki_mp3)
add_test(NAME polyphase_proof COMMAND polyphase_proof)

add_executable(audio_encode tests/audio_encode.cpp)
target_include_directories(audio_encode PRIVATE src)
target_link_libraries(audio_encode PRIVATE enki_mp3)

add_executable(mp3_decode_minimp3 tests/mp3_decode_minimp3.cpp)

add_executable(band21_probe tests/band21_probe.cpp)
target_include_directories(band21_probe PRIVATE src)
target_link_libraries(band21_probe PRIVATE enki_mp3)

add_executable(block_proof tests/block_proof.cpp)
target_include_directories(block_proof PRIVATE src)
target_link_libraries(block_proof PRIVATE enki_mp3)
add_test(NAME block_proof COMMAND block_proof)

add_executable(step3_probe tests/step3_probe.cpp)
target_include_directories(step3_probe PRIVATE src)
target_link_libraries(step3_probe PRIVATE enki_mp3)

add_executable(granule_referee tests/granule_referee.cpp)
