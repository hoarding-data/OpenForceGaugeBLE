# ESP32-C3 and HX711 wiring

The example defaults are for a bench prototype, not a universal pinout.

| HX711 | ESP32-C3 reference target |
|---|---|
| VCC | compatible 3.3 V supply |
| GND | GND |
| DOUT / DT | GPIO4 |
| SCK / CLK | GPIO5 |
| E+ / E- | load-cell bridge excitation |
| A+ / A- | differential signal (sometimes S+ / S-) |

Edit `examples/HX711ForceGauge/GaugeConfig.h` if those GPIOs are unavailable on the exact board. Confirm the board schematic: GPIO labels, USB/JTAG assignments, boot strapping, LED wiring, and exposed pins vary among ESP32-C3 products.

Use the load-cell datasheet or resistance measurements to identify bridge wires; insulation colors are not standardized. Reverse signal inputs or keep a negative calibration slope when polarity is reversed—do not take the absolute value. Connect grounds. Never apply 5 V logic to ESP32-C3 GPIO.

Many HX711 modules have different analog/digital supply arrangements and some perform poorly at 3.3 V. Inspect the breakout schematic and verify excitation, logic thresholds, regulator/dropout, decoupling, and common ground. USB bench power is the only assumed v0.1 supply.

The HX711 RATE input selects nominal 10 SPS low or 80 SPS high. Some boards hardwire it. Do not copy a solder modification without the actual board schematic. The firmware reports observed data-ready events every five seconds so the real rate can be recorded.

Keep SCK high pulses within the HX711 datasheet limit: a prolonged high powers the ADC down. The selected driver clocks a conversion only after data-ready and the firmware performs no blocking multi-sample driver calls.

## Mechanical/electrical safety

Use rated fixtures and a safe known-weight benchtop setup. Keep the body and valuable equipment outside the load path. Do not shock-load, exceed any component's verified rating, inject external power while USB is attached without a safe power path, or infer capacity from ADC range.
