#!/bin/sh
# mojo2hexagon.sh with stub mojo and docker: clean IR is retargeted, IR
# with a call out of the kernel or with RISC-V attributes the retarget
# does not know is refused.
D=$(cd "$(dirname "$0")/../.." && pwd) T=$(mktemp -d); trap 'rm -rf $T' EXIT
mkdir $T/bin
cat > $T/bin/mojo <<'S'
#!/bin/sh
[ "$1" = --version ] && { echo "Mojo stub"; exit 0; }
while [ $# -gt 1 ]; do [ "$1" = -o ] && { cp "$IR" "$2"; exit 0; }; shift; done
exit 1
S
cat > $T/bin/docker <<'S'
#!/bin/sh
for a; do o=$a; done; touch "$o"
S
chmod +x $T/bin/mojo $T/bin/docker
F=$D/tools/tests/data/mojo-rv32.ll r=0
run() { IR=$1 MOJO=$T/bin/mojo PATH=$T/bin:$PATH sh -c "cd $T && $D/tools/mojo2hexagon.sh k.mojo out/k.o" > $T/log 2>&1; }
: > $T/k.mojo
run $F || { echo "FAIL clean IR refused"; cat $T/log; r=1; }
grep -q 'hexagon-unknown-none-elf' $T/out/k.hexagon.ll || { echo "FAIL triple not retargeted"; r=1; }
sed 's/+32bit,+i"/+32bit,+i,+m"/' $F > $T/feat.ll
run $T/feat.ll && { echo "FAIL extra target feature accepted"; r=1; }
sed 's/  ret i32 %b/  %c = call i32 @ext(i32 %b)\n  ret i32 %c/' $F > $T/call.ll
echo 'declare i32 @ext(i32)' >> $T/call.ll
run $T/call.ll && { echo "FAIL external call accepted"; r=1; }
[ $r = 0 ] && echo "mojo2hexagon-test: PASS"
exit $r
