// RGB builds only. The assembler embeds the exact same flash data in the
// simulator. No shadow copy in SRAM; no image library or filesystem on device.
#ifndef SHUNIU_ART
#define SHUNIU_ART "receiver/themes/art/"
#endif
#define FACE_ASSET(type, name, file, size, bytes)                                    \
  extern const type name[size];                                               \
  __asm__(".pushsection .rodata.shuniu_art,\"a\"\n.balign 4\n.global " #name    \
          "\n" #name ":\n.incbin \"" SHUNIU_ART file "\"\n"             \
          ".if (. - " #name ") != (" #size ") * " #bytes "\n"                 \
          ".error \"invalid theme asset size: " file "\"\n.endif\n.popsection\n")
FACE_ASSET(uint16_t, reef_pixels, "reef.rgb565", 480 * 272, 2);
FACE_ASSET(uint16_t, dial_pixels, "dial.rgb565", 97 * 97 + 151 * 151 + 179 * 179, 2);
FACE_ASSET(uint8_t, face_digits, "digits.mask", 104027, 1);
FACE_ASSET(uint8_t, face_letters, "labels.mask", 64 * 12, 1);
FACE_ASSET(uint8_t, face_icons, "icons.mask", 8 * 18 * 2, 1);
#undef FACE_ASSET
