ASSERT(_iram_end <= 0x403b0000, "ELRS sample ring overlaps IRAM")
ASSERT(_bss_end <= 0x3fcc0000, "ELRS sample ring overlaps static data")
