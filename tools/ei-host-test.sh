#!/bin/bash
# ei-host-test.sh EI_DIR OUT [N [MIN]]: build tools/ei-host/ei_host.cpp with
# the Edge Impulse export natively (g++, same SDK sources and defines as the
# ADSP build) and run it: N windows per motion from ei_motion.c, each motion
# must be its own top class in MIN percent of them. Runs on a CIL lease.
# EI_MOTION_DEFS adds -D options to the ei_motion.c compile (shape fitting).
set -euo pipefail
E=${1:?EI_DIR} O=${2:?OUT} N=${3:-200} MIN=${4:-95}
W=$(cd "$(dirname "$0")/.." && pwd)
S=$E/edge-impulse-sdk
A=$W/zroot/apps/mandel/src
command -v g++ >/dev/null || sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq g++ >/dev/null
DEF="-DEI_PORTING_POSIX=1 -DEIDSP_USE_CMSIS_DSP=0 -DEI_CLASSIFIER_TFLITE_ENABLE_CMSIS_NN=0
 -DEIDSP_QUANTIZE_FILTERBANK=0 -DTF_LITE_STATIC_MEMORY=1 -DTF_LITE_DISABLE_X86_NEON=1"
INC="-I$E -I$E/tflite-model -I$E/model-parameters -I$S/third_party/flatbuffers/include
 -I$S/third_party/gemmlowp -I$S/third_party/ruy -I$A"
DEF=$(echo $DEF) INC=$(echo $INC)
mkdir -p $O/obj
if [ ! -f $O/libei.a ]; then
	{ find $S/tensorflow/lite/kernels $S/tensorflow/lite/core $S/tensorflow/lite/micro -name '*.cc' |
		grep -Ev '/(test|benchmarks|examples|tools|cortex_m|xtensa|ceva|arc_mli|ethos_u|cmsis_nn)/'
	  ls $E/tflite-model/*.cpp $S/porting/posix/*.c* $S/dsp/memory.cpp $S/dsp/kissfft/kiss_fft.cpp \
		$S/dsp/kissfft/kiss_fftr.cpp $S/dsp/dct/fast-dct-fft.cpp $S/tensorflow/lite/c/common.c; } |
	while read -r f; do
		case $f in *.c) c="gcc -std=c11" ;; *) c="g++ -std=c++17" ;; esac
		echo "$c -O2 $DEF $INC -c $f -o $O/obj/$(echo ${f#$E/} | tr / _).o"
	done | xargs -P"$(nproc)" -I{} sh -c '{}' > $O/sdk.log 2>&1
	ar rcs $O/libei.a $O/obj/*.o
fi
gcc -std=c11 -O2 ${EI_MOTION_DEFS:-} -I$A -c $A/ei_motion.c -o $O/ei_motion.o
g++ -std=c++17 -O2 $DEF $INC -c $W/tools/ei-host/ei_host.cpp -o $O/ei_host.o
g++ -o $O/ei_host $O/ei_host.o $O/ei_motion.o $O/libei.a -lm
$O/ei_host $N $MIN ${ONLY:-}
