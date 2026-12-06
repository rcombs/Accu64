/* Keep the static guest clear of the fixed code, surface and PCM regions. */
ASSERT(__bss_end <= 0x80340000, "I-cache refresh fixture overlaps its fixed buffers");
