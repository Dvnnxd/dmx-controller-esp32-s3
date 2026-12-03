"""esp_dmx 4.1.0: initialise UART2 on targets with three hardware UARTs.

DMX_NUM_MAX is a C enum, so '#if DMX_NUM_MAX > 2' is false in the
preprocessor. The zero-initialised third context then contains a NULL dev.
The GPIO sniffer context has the same guard (default must be -1, not 0).
Use the same SoC macro as esp_dmx's port enum. Exact-match and idempotent;
fail if the pinned dependency no longer has the expected source structure.
"""
from pathlib import Path

Import("env")

hal = (Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV") /
       "esp_dmx" / "src" / "dmx" / "hal")
old = b"#if DMX_NUM_MAX > 2"
new = b"#if SOC_UART_NUM > 2"
for name in (() if env.IsCleanTarget() else ("uart.c", "gpio.c")):
    source = hal / name
    data = source.read_bytes()
    if data.count(old) == 1:
        source.write_bytes(data.replace(old, new, 1))
        print("esp_dmx 4.1.0: applied UART2 context guard fix in " + name)
    elif old not in data and data.count(new) == 1:
        pass
    else:
        raise RuntimeError("Unexpected esp_dmx source; review UART2 patch: " + str(source))
