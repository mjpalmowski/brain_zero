/* Match PlatformIO's static RAM accounting. 35% of 320 KiB is 114688 bytes. */
ASSERT(SIZEOF(.dram0.data) + SIZEOF(.dram0.bss) + SIZEOF(.noinit) < 114688,
       "brain_zero static RAM must be below 35% of 320 KiB")

/* Fixed across Wi-Fi/BLE and OTA slots. The SDK must leave these last 16 bytes
   of RTC slow RAM untouched, including on startup. */
PROVIDE(brain_zero_restart_record = ORIGIN(rtc_slow_seg) + LENGTH(rtc_slow_seg) - 16);
ASSERT(_rtc_force_slow_end <= brain_zero_restart_record, "RTC restart record overlaps SDK data")
