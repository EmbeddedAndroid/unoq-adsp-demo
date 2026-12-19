# LED matrix effects on the ADSP

Zephyr on the Hexagon ADSP renders every frame of the 13x8 LED matrix.
The effect and its parameters are chosen at run time from the Zephyr shell
on the DSP console, or by a parameter request from Linux. The board boots
into the attract loop (`fx auto`); the Mandelbrot zoom is opt-in, as it is
hard to read at 13x8.

## Use it

Log in on the board and open the DSP console, a pty the relay exposes
(the image has busybox microcom; Ctrl-X quits):

    microcom /dev/ttyHEX0

Scripts can drive it without a terminal, as the LAVA check does:
`printf 'fx list\r' > /dev/ttyHEX0` with `cat /dev/ttyHEX0` reading.

Press Enter for the `zhex:~$` prompt. `Tab` completes, `fx` alone prints
the parameters in force.

| command | effect |
|---|---|
| `fx list` | effects, `*` marks the one running |
| `fx auto` | attract loop (boot default): a pass of the text banner, then fire, ripple, life and rain for 12 s each at `fx speed 100` |
| `fx mandel` | Mandelbrot deep zoom, the heavy compute scene |
| `fx mojo`, `fx c` | Mandelbrot with the Mojo or the C escape-time loop (C at boot); the kernel stays chosen for later `fx mandel`. A build without the Mojo object refuses `fx mojo` and keeps C |
| `fx bench [runs]` | times one Mandelbrot frame with each kernel at the current clock (default 10 runs, 1..100), see docs/bench.md |
| `fx ramp` | brightness test, see below |
| `fx rain`, `fx ripple`, `fx life` | falling drops, spreading rings, Game of Life with fading trails |
| `fx text "HELLO"` | scrolling text (A-Z, 0-9, `!',-.:?`), `fx text` alone keeps the last text; the attract loop shows the same text (default `ZEPHYR ON HEXAGON`) |
| `fx fire` | flames rising from the bottom row |
| `fx spectrum` | spectrum analyser, see below |
| `fx ei [idle\|snake\|updown\|wave\|random\|auto]` | Edge Impulse motion classifier on the DSP, see below |
| `fx expr "sin(t-hypot(x-6,y-3.5))"` | formula mode, see below |
| `fx speed 10..400` | effect speed in percent |
| `fx bright 1..15` | peak level; lit LEDs stay lit |
| `fx contrast 0..15` | levels below this are off |
| `fx seed N` | random seed (rain, ripple, life, fire, spectrum noise); restarts the effect |
| `fx status` | parameters, Mandelbrot kernel (and whether Mojo is built in), frame number, render time |

Out-of-range values and bad formulas are refused with a message and
change nothing.

From a Linux shell, the same parameters go through the control block:

    zhex-relay set effect=ripple speed=150
    zhex-relay set expr='x==floor(t*4%13)' effect=expr
    zhex-relay set effect=ei ei=wave

It prints `request N: ok` (exit 0), the DSP's reason for a refusal (exit
2), or a local parse error (exit 1). `cat /run/zhex/status` shows the
effect and parameters in force (`fx_*`), the request counters, and the
newest frame as 104 hex digits (`frame=`, one per LED, row by row).

## Formula mode

`f(t, i, x, y)` as on tixy.land: `t` seconds, `i` LED index 0..103, `x`
0..12, `y` 0..7. The brightness is `|f|` clamped to 0..1, so a tixy
formula pastes as it is (the sign, red or white there, is dropped).

- Operators: `+ - * / %`, comparisons (`==`, `===`, `!=`, `<` ...),
  `&& || !`, bitwise `& | ^ ~` on the integer part, `c ? a : b`.
- Functions: `sin cos tan abs sqrt floor ceil round sign min max atan2
  hypot pow random`, constant `PI`; a `Math.` prefix is accepted.
- Q16.16 fixed point: values saturate at +-32768, division by zero gives
  0, `pow` takes integer exponents, `**` is not supported.
- At most 127 characters, 128 operations, nesting depth 16.

Some to try:

    fx expr "sin(t-hypot(x-6,y-3.5))"       ring waves from the centre
    fx expr "x==floor(t*6)%13"              scanning column
    fx expr "random()<0.1"                  sparkle
    fx expr "(x^y)%5==floor(t)%5"           xor pattern
    fx expr "sin(x/2+t)*cos(y/2-t)"         plasma

## Spectrum analyser

`fx spectrum` computes a 128 point FFT on the DSP every frame, in fixed
point (the app builds with `CONFIG_FPU=n`). The input is synthesized, not
recorded: a chord progression (Am, F, C, G, 2 s each) plus a chirp that
sweeps from 150 Hz to 3.6 kHz every 6 s and a little noise, sampled at
8 kHz and Hann windowed. The 13 columns are log-spaced bands from 125 Hz
to 3.9 kHz, 3 dB per row; bars fall at 14 rows per second and leave a dim
peak dot for 400 ms.

## Edge Impulse

`fx ei` runs the Edge Impulse continuous motion recognition model (public
project 43, deploy v38: spectral features, int8 EON compiled NN, k-means
anomaly; labels idle, snake, updown, wave) on the DSP. It is an
interactive mode only; the attract loop does not show it.

While the effect is on the panel, a thread below the frame loop draws a
fresh 2 s accelerometer window (125 x 3 samples at 62.5 Hz) of the picked
motion every 2 s and classifies it. The windows are synthetic
(src/ei_motion.c): a shape per motion with a random phase, amplitude,
rate, tilt and noise on every draw, so the scores move from one inference
to the next. The presenter picks the input:

| command | input |
|---|---|
| `fx ei idle`, `snake`, `updown`, `wave` | that motion |
| `fx ei random` | a motion picked at random for each window |
| `fx ei auto` | idle, snake, updown, wave in turn (the default) |
| `fx ei` | the effect with the last input |

A new input is classified at once. Picking another effect stops the
classifier (an inference already running finishes).

The panel first scrolls `EI ON DSP`, then shows the newest inference:
the top class initial (I, S, U, W) on the left, the low five bits of the
inference number under it (low bit right), and one score bar per class
on the right (idle, snake, updown, wave; 8 rows = 100 %, the top class
bright).

Every inference is one line on the DSP console:

    zhex ei: #24 input wave (auto): idle 0.09 snake 0.01 updown 0.00 wave 0.90, anomaly 0.35 -> wave, 63934 us

and `zhex-ei-watch` on Linux prints the same lines with the load of the
A53 cores since the previous one (from /proc/stat), to show that the Arm
side only relays frames. `/run/zhex/status` has the input in force
(`fx_ei=`) and the inference on the panel (`frame_hint=`).

Demo script:

1. `fx ei idle` on /dev/ttyHEX0: after the `EI ON DSP` banner (about
   6 s), the I and a full idle bar.
2. `fx ei wave` (or `snake`, `updown`, `random`): the panel follows within
   a second; the scores differ a little on every window.
3. `zhex-ei-watch` in a Linux shell: one line per inference, about 65 ms
   on the DSP each, with the A53 load next to it.

The windows were fitted to the model with tools/ei-host-test.sh, which
builds the same export and SDK for x86 on a lease and classifies 500
draws per motion: idle, snake and updown come out as themselves every
time, wave in about 98 % (the rest as snake or idle).

The model and SDK come from the Edge Impulse export in
github.com/edgeimpulse/firmware-nordic-nrf52840dk-nrf5340dk (pinned in
tools/setup-vm.sh). The app links picolibc built from source with
patches/picolibc-hexagon-ieeefp.patch and uses the toolchain's libc++
headers only (cxx/__config_site, src/cxx_rt.cpp), as the toolchain's
prebuilt C and C++ libraries start at v68. One inference takes 64 to
66 ms on the ADSP with the frame loop running (LAVA 731067).

## Brightness levels (ramp test)

`fx ramp` shows a fixed frame. Top four rows: the 16 host levels spread
over 13 columns (0 1 3 4 5 6 8 9 10 11 13 14 15). Bottom four rows,
columns 0 to 7: host levels 0, 2, .. 14, which are the STM32 driver's
eight levels 0 to 7.

What the hardware can show, from the code: the STM32 bridge maps the
host's 4-bit level `v` to `v ? max(1, v >> 1) : 0`, and the charlieplex
driver (EmbeddedAndroid/zephyr 581220918c,
drivers/display/display_charlieplex_led_matrix.c, `grayscale-bits = <3>`
in the UNO Q board DT) lights a pixel of level `B` in `B` of 7
sub-frames: eight linear duty levels, 0/7 to 7/7, one LED lit at a time
at 100 Hz refresh. Linear duty looks compressed at the top to the eye,
so levels 5 to 7 are expected to look alike. How many look distinct on
the panel needs a look at the ramp (no camera on the bench).

## Add an effect

One render function and one line in the effect table, then a rebuild of
the ADSP image and a DSP restart; Linux keeps running.

1. In `zroot/apps/mandel/src/fx_effects.c`:

       static void sparkle_render(struct fx_ctx *c, uint8_t *pix)
       {
               memset(pix, 0, ZHEX_NPIX);
               for (int k = 0; k < 6; k++)
                       pix[fx_rand(c) % ZHEX_NPIX] = 15;
       }

   and in `fx_effects[]`:

       [ZHEX_FX_SPARKLE] = { "sparkle", "random twinkles", NULL, sparkle_render, 0 },

2. Name it at the end of `ZHEX_FX_LIST` in `shared/zhex_shm.h`:
   `X(SPARKLE, "sparkle")`. The shell's `fx sparkle` comes from the table.
   A relay that was not rebuilt shows the new effect as `?` in its status.
3. Build in the Hexagon container on the build VM (tools/setup-vm.sh
   prepared ~/work there and `$A` holds its ssh arguments) and fetch the
   image:

       FP=$(tools/fp.sh)
       tar czf - tools zroot shared relay patches | ssh $A "tar xzf - -C work"
       ssh $A "cd work && sudo docker run --rm -v \$HOME/work:/work -w /work \
           -e LIST=mandel:zroot/apps/mandel zephyr-hexagon:1 \
           bash /work/tools/build-adsp.sh $FP"
       ssh $A "cat work/out/$FP/mandel.mbn" > mandel.mbn

   The same build leaves the matching relay in `out/$FP/zhex-relay`.

4. Copy mandel.mbn to the board, then on the board:

       cp mandel.mbn /lib/firmware/qcom/qcm2290/zhex-mandel.mbn
       r=$(grep -l adsp /sys/class/remoteproc/*/name); r=${r%/name}
       echo stop > $r/state; echo start > $r/state

   The DSP comes back in the attract loop; `fx sparkle` on /dev/ttyHEX0.

`render` writes 104 levels 0..15 per frame (25 fps); `c->t_ms` is the
effect time (scaled by `fx speed`), `c->dt_ms` the step since the last
frame, `fx_rand(c)` a seeded random number. Brightness and contrast are
applied after `render` unless the table entry's last field is 1. The
host test (`zroot/apps/mandel/tests/fx_test.c`) renders every effect in
the table for a while and checks the levels stay within 0..15.

## How it works

- `shared/zhex_shm.h`: the control block at 0x53508000, after the frame
  ring. Linux writes its half (console input ring, parameter request
  and its sequence number); the DSP writes its own half on separate cache
  lines (ring read index, last request handled and its status, the
  parameters in force). The DSP invalidates the Linux half once per frame
  and cleans its own after each change, like the frame ring.
- `zroot/apps/mandel/src/shell_ring.c`: a Zephyr shell transport. Output
  goes to the RAM log ring that the relay already shows on /dev/ttyHEX0;
  input comes from the control block's ring, which the relay fills from
  the pty. The frame loop wakes the shell thread when input is pending.
- `zroot/apps/mandel/src/fx.c`: one check for every request, from the
  shell or from Linux; the frame loop picks an accepted request up at the
  next frame.
- A request or typed input left from before a DSP restart is not
  replayed: the DSP starts in the attract loop with the defaults.
