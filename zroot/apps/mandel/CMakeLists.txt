# SPDX-License-Identifier: Apache-2.0
# EI_DIR: the Edge Impulse export's root (edge-impulse-sdk/, model-parameters/,
# tflite-model/), from tools/setup-vm.sh.
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zhex_mandel)

if(NOT EI_DIR)
  message(FATAL_ERROR "set EI_DIR to the Edge Impulse export")
endif()
set(S ${EI_DIR}/edge-impulse-sdk)

set(SHARED ${CMAKE_CURRENT_SOURCE_DIR}/../../../shared)
target_include_directories(app PRIVATE ${SHARED} ${SHARED}/bench src)
target_sources(app PRIVATE src/main.c src/fx.c src/fx_effects.c src/fx_expr.c
			   src/fx_mandel.c src/fx_spectrum.c src/shell_ring.c
			   ${SHARED}/bench/zhex_bench_mandel.c)
# clk and bench use the board's q6clk driver
if(CONFIG_ZHEX_Q6CLK)
  target_sources(app PRIVATE src/bench.c)
endif()
# ZHEX_MOJO_OBJ: shared/bench/zhex_bench_mandel.mojo built by
# tools/mojo2hexagon.sh; bench times it next to the C frame and "fx mojo"
# runs the effect on it.
if(ZHEX_MOJO_OBJ)
  target_sources(app PRIVATE ${ZHEX_MOJO_OBJ})
  target_compile_definitions(app PRIVATE ZHEX_MOJO=1)
endif()

file(GLOB_RECURSE EI_TFLM
  ${S}/tensorflow/lite/kernels/*.cc
  ${S}/tensorflow/lite/core/*.cc
  ${S}/tensorflow/lite/micro/*.cc)
list(FILTER EI_TFLM EXCLUDE REGEX ".*/(test|benchmarks|examples|tools|cortex_m|xtensa|ceva|arc_mli|ethos_u|cmsis_nn)/.*")
file(GLOB EI_MODEL ${EI_DIR}/tflite-model/*.cpp)

# libc++ headers from the toolchain, ahead of the C library for #include_next
set(LIBCXX $ENV{HEXAGON_TOOLCHAIN_PATH}/target/hexagon-unknown-linux-musl/usr/include/c++/v1)
target_include_directories(app BEFORE PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/cxx>
  $<$<COMPILE_LANGUAGE:CXX>:${LIBCXX}>)
target_include_directories(app PRIVATE ${EI_DIR} ${EI_DIR}/tflite-model ${EI_DIR}/model-parameters
                           ${S}/third_party/flatbuffers/include ${S}/third_party/gemmlowp
                           ${S}/third_party/ruy)
target_sources(app PRIVATE
  src/ei.cpp
  src/ei_motion.c
  src/cxx_rt.cpp
  ${S}/porting/zephyr/ei_classifier_porting.cpp
  ${S}/porting/zephyr/debug_log.cpp
  ${S}/dsp/memory.cpp
  ${S}/dsp/kissfft/kiss_fft.cpp
  ${S}/dsp/kissfft/kiss_fftr.cpp
  ${S}/dsp/dct/fast-dct-fft.cpp
  ${S}/tensorflow/lite/c/common.c
  ${EI_TFLM}
  ${EI_MODEL})

# Hexagon v66 has no HVX here and no CMSIS; plain TFLite Micro reference
# kernels and kissfft.
target_compile_definitions(app PRIVATE
  EIDSP_USE_CMSIS_DSP=0 EI_CLASSIFIER_TFLITE_ENABLE_CMSIS_NN=0
  EIDSP_QUANTIZE_FILTERBANK=0 TF_LITE_STATIC_MEMORY=1 TF_LITE_DISABLE_X86_NEON=1
  EI_PORTING_ZEPHYR=1)

# ZHEX_APP_OPT: e.g. -O3, for the app (and so both workloads) only. Set on
# the sources: target options land before Zephyr's -O2 and lose to it.
if(ZHEX_APP_OPT)
  separate_arguments(opt UNIX_COMMAND "${ZHEX_APP_OPT}")
  get_target_property(app_srcs app SOURCES)
  set_property(SOURCE ${app_srcs} TARGET_DIRECTORY app APPEND PROPERTY COMPILE_OPTIONS ${opt})
endif()
