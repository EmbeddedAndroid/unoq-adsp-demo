# SPDX-License-Identifier: Apache-2.0
# The shared ADSP/STM32 workloads (shared/bench) on the STM32U585. EI_DIR:
# the Edge Impulse export, as for zroot/apps/mandel.
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zhex_bench)

# sysbuild does not forward these to the image: take them from the environment
if(NOT EI_DIR)
  set(EI_DIR $ENV{EI_DIR})
endif()
if(NOT ZHEX_SRC)
  set(ZHEX_SRC $ENV{ZHEX_SRC})
endif()
if(NOT EI_DIR)
  message(FATAL_ERROR "set EI_DIR to the Edge Impulse export")
endif()
if(NOT ZHEX_SRC)
  message(FATAL_ERROR "set ZHEX_SRC to the unoq-adsp-demo tree")
endif()
set(S ${EI_DIR}/edge-impulse-sdk)

file(GLOB_RECURSE EI_TFLM
  ${S}/tensorflow/lite/kernels/*.cc
  ${S}/tensorflow/lite/core/*.cc
  ${S}/tensorflow/lite/micro/*.cc)
list(FILTER EI_TFLM EXCLUDE REGEX ".*/(test|benchmarks|examples|tools|cortex_m|xtensa|ceva|arc_mli|ethos_u|cmsis_nn)/.*")
file(GLOB EI_MODEL ${EI_DIR}/tflite-model/*.cpp)

target_include_directories(app PRIVATE ${ZHEX_SRC}/shared/bench ${ZHEX_SRC}/zroot/apps/mandel/src
                           ${EI_DIR} ${EI_DIR}/tflite-model ${EI_DIR}/model-parameters
                           ${S}/third_party/flatbuffers/include ${S}/third_party/gemmlowp
                           ${S}/third_party/ruy)
target_sources(app PRIVATE
  src/main.c
  src/ei_port.cpp
  ${ZHEX_SRC}/shared/bench/zhex_bench_mandel.c
  ${ZHEX_SRC}/shared/bench/zhex_bench_ei.cpp
  ${ZHEX_SRC}/zroot/apps/mandel/src/ei_motion.c
  ${S}/porting/zephyr/ei_classifier_porting.cpp
  ${S}/porting/zephyr/debug_log.cpp
  ${S}/dsp/memory.cpp
  ${S}/dsp/kissfft/kiss_fft.cpp
  ${S}/dsp/kissfft/kiss_fftr.cpp
  ${S}/dsp/dct/fast-dct-fft.cpp
  ${S}/tensorflow/lite/c/common.c
  ${EI_TFLM}
  ${EI_MODEL})

# The same code as on the ADSP: TFLite Micro reference kernels and kissfft,
# no CMSIS-NN/CMSIS-DSP.
target_compile_definitions(app PRIVATE
  EIDSP_USE_CMSIS_DSP=0 EI_CLASSIFIER_TFLITE_ENABLE_CMSIS_NN=0
  EIDSP_QUANTIZE_FILTERBANK=0 TF_LITE_STATIC_MEMORY=1 TF_LITE_DISABLE_X86_NEON=1
  EI_PORTING_ZEPHYR=1)
