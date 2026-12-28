# The secondary program has a separate ABI. Only assembly/data symbols cross
# the boundary; never link call0 C objects into Zephyr's windowed runtime.
file(READ "${SRC}" code)
string(REPLACE "\t.text\n" "\t.section .iram1.twin_worker,\"ax\",@progbits\n" code "${code}")
if(NOT code MATCHES "[.]iram1[.]twin_worker" OR code MATCHES "[.]rodata|[.]text[ \n]|[\t]call(x|4|8|12)")
  message(FATAL_ERROR "Unexpected worker ABI or external section")
endif()
file(WRITE "${DST}" "${code}")
