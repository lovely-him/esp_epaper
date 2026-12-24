# esp_epaper

SSD1680 / SSD1681 e-paper driver for ESP-IDF.

## Experimental fast refresh

> [!WARNING]
> PARTIAL / GRAY fast refresh and custom waveforms may cause permanent image
> retention or panel damage. Long-term panel life has not been validated;
> software limits do not guarantee panel safety. Use at your own risk.

- Kconfig caps drive pulses and gray doses at 1..8; defaults are conservative
  (binary 4/4, gray dose table in `EPD_GRAY_DOSE_DEFAULT`).
- Do not raise one-direction push counts beyond what has been calibrated for
  your panel; overdrive can permanently damage it.

## License

MIT — see [LICENSE](LICENSE).
