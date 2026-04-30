| Amp Pin | RP2040 Pin | Notes |
| :--- | :--- | :--- |
| **VIN** | 5V / VBUS | Provides better volume/power than 3.3V. |
| **GND** | GND | Any ground pin on the RP2040. |
| **SD** | Disconnected | Leave floating for "Mono (L+R)/2" mode. |
| **GAIN** | Disconnected | Leave floating for default 9dB gain or connect to GND for 12dB gain |
| **DIN** | GP5 | Defined in code: `i2s.setDATA(5)`. |
| **BCLK** | GP3 | Defined in code: `i2s.setBCLK(3)`. |
| **LRC** | GP4 | Philhower core uses BCLK + 1 for LRCK/WS. |