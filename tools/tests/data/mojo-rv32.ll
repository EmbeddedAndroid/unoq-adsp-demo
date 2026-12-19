; ModuleID = 'kernel'
source_filename = "kernel"
target datalayout = "e-m:e-p:32:32-i64:64-n32-S128"
target triple = "riscv32-unknown-unknown-elf"

define dso_local i32 @k(i32 %a) #0 {
  %b = add i32 %a, 1
  ret i32 %b
}

attributes #0 = { "target-cpu"="generic-rv32" "target-features"="+32bit,+i" }
