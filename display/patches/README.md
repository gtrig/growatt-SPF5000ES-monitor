# MQTT PSRAM patch

`mqtt_client_psram.patch` patches the upstream ESP-IDF mqtt component
(`components/mqtt/esp-mqtt/mqtt_client.c`) so `esp_mqtt_client_start()`
creates its worker task with `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`
(`xTaskCreatePinnedToCoreWithCaps` / `xTaskCreateWithCaps`), instead of a
plain internal-DRAM 6,144-byte stack.

## Why it is not applied by default

There is no clean local component override for the IDF `mqtt` component
in ESP-IDF 5.5.6: duplicating the component in `display/components/mqtt/`
would duplicate the whole upstream library, and patching `$IDF_PATH`
is not reproducible from a clean checkout. The fix in
`display/main/main.c` therefore moves the LVGL adapter task to PSRAM,
which frees 16 KiB of internal heap and makes the upstream internal
MQTT task allocatable on a fresh boot. The patch is kept here for
documentation and for use in a local `$IDF_PATH` checkout:

```bash
cd $IDF_PATH
patch -p1 < ../display/patches/mqtt_client_psram.patch
cd display && idf.py build
```

The fix in `main.c` and the diagnostics/backoff in `mqtt_mon.c` are the
primary fix; the patch is optional.
