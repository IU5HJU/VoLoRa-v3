# Libreria nativa dell'app VoLoRa Chat (passo 4): Codec2 modo 1200 + ponte JNI. I sorgenti di Codec2 (esp32_codec2 1.0.7) li copia scripts/patch-android.py in ./codec2 dal repository
# (third_party/VoLoRa-v2/third_party/esp32_codec2-1.0.7/src): niente duplicati nel repository. Stesso elenco di file del Makefile della v2 (`CODEC2_SRC`), compilato come sulle schede.
cmake_minimum_required(VERSION 3.10)
project(volora_codec2 C)
set(C2 ${CMAKE_CURRENT_SOURCE_DIR}/codec2)
set(C2_FILES codec2.c codec2_fft.c kiss_fft.c kiss_fftr.c lpc.c lsp.c nlp.c pack.c phase.c postfilter.c quantise.c sine.c
  interp.c mbest.c newamp1.c newamp2.c filter.c codebook.c codebookd.c codebookge.c codebookjmv.c codebookjvm.c
  codebooklspmelvq.c codebookmel.c codebooknewamp1.c codebooknewamp1_energy.c codebooknewamp2.c codebooknewamp2_energy.c
  dump.c mpdecode_core.c phi0.c golay23.c)
set(SRC "")
foreach(f ${C2_FILES})
  list(APPEND SRC ${C2}/${f})
endforeach()
add_library(volora_codec2 SHARED ${SRC} ${CMAKE_CURRENT_SOURCE_DIR}/vl_alloc.c ${CMAKE_CURRENT_SOURCE_DIR}/vl_codec2.c ${CMAKE_CURRENT_SOURCE_DIR}/vl_codec2_jni.c)
target_include_directories(volora_codec2 PRIVATE ${C2} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(volora_codec2 PRIVATE -O2 -w)
target_link_libraries(volora_codec2 m log)
