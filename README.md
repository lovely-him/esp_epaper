# esp_epaper

SSD1680 / SSD1681 e-paper driver for ESP-IDF.

## Experimental fast refresh

> [!WARNING]
> PARTIAL fast refresh and custom waveforms may cause permanent image
> retention or panel damage. Long-term panel life has not been validated;
> software limits do not guarantee panel safety. Use at your own risk.

- PARTIAL is a unified K/D/L/W refresh with a single dose table
  (`EPD_DOSE_DEFAULT`); Kconfig caps each dose at 1..8.
- Stable white pixels get a push-white maintenance scan after the configured
  number of real scans; black and intermediate levels are never maintained.
- Stable intermediate levels are intended to be entered from a uniform K or W
  baseline; intermediate-to-intermediate transitions are not reliable with the
  current waveform.
- Do not raise one-direction push counts beyond what has been calibrated for
  your panel; overdrive can permanently damage it.

## License

MIT — see [LICENSE](LICENSE).
