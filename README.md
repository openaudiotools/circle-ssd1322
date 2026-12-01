# circle-ssd1322

A driver for **SSD1322** 4-bit grayscale OLED controllers over 4-wire SPI, written for [Circle](https://github.com/rsta2/circle), the bare-metal C++ environment for the Raspberry Pi. It targets 128x64 panels such as the Newhaven `NHD-2.7-12864WDW3-M`, the display used on the norns and Norns Shield XL.

The driver implements Circle's `CDisplay` interface, so it is used the same way as the SSD1306/SSD1309 drivers in `addon/display`. It uses the `I8` color model, where a raw color is a gray level from 0 to 15. Apps that render whole frames can push one with `WriteFrame()` in a single SPI transfer.

On this panel every pixel is driven by two adjacent SSD1322 segments. So one pixel takes a whole byte of controller RAM (the gray level in both nibbles), and the panel occupies controller columns 28–91. A frame is 8 KB on the wire. The init sequence and these values follow the [norns matron driver](https://github.com/monome/norns/blob/main/matron/src/hardware/screen/ssd1322.cc).

It was written for [Enginornium](https://github.com/openaudiotools/enginornium), a bare-metal firmware for the Norns Shield XL. It does not depend on that project.

> **Status:** works on a shieldXL with a Pi 3B+ (2026-12-01). A full-frame test pattern fills the panel, the gray levels ramp evenly, and rotation 0 shows it the right way up. Sending frames by DMA (`StartWriteFrame()`) works too (2026-12-02). `SetRotation(180)` and partial updates through `SetPixel()`/`SetArea()` have not been tried on hardware yet.

## Usage

```cpp
#include <ssd1322/ssd1322display.h>

CSPIMaster      m_SPIMaster (10000000, 0, 0, 0);
CSSD1322Display m_Display (&m_SPIMaster, /*DC*/ 5, /*RESET*/ 6);    // norns shield pins

// ...after m_SPIMaster.Initialize ()
m_Display.Initialize ();
m_Display.SetPixel (10, 10, CSSD1322Display::White);

static u8 Frame[CSSD1322Display::FrameBytes];   // 128x64, one gray level (0..15) per byte
m_Display.WriteFrame (Frame);
```

### Sending frames by DMA

A frame is 8 KB, about 6.5 ms at 10 MHz. With `CSPIMaster` the CPU waits for all of it. Pass a `CSPIMasterDMA` instead, and `StartWriteFrame()` copies the frame, sends it by DMA, and returns at once:

```cpp
CSPIMasterDMA   m_SPIMaster (&m_Interrupt, 10000000, 0, 0);
CSSD1322Display m_Display (&m_SPIMaster, /*DC*/ 5, /*RESET*/ 6);

// in the main loop
if (!m_Display.IsBusy ())
{
	m_Display.StartWriteFrame (Frame);     // returns FALSE while the last frame is still being sent
}
```

Commands, `WriteFrame()`, `SetPixel()` and `SetArea()` stay polled, and they first wait for a running frame transfer to finish. The DMA completion interrupt runs on core 0, so call `StartWriteFrame()` from core 0.

`SetRotation(0)` gives the orientation used on norns shields (remap `0x04`), and `SetRotation(180)` the one used on the original CM3 norns (remap `0x16`). `SetColumnOffset()` moves the panel's window inside the controller RAM, in column addresses (2 pixels each). The default is 28.

## Building

Configure and build Circle first. Then run:

```sh
make CIRCLEHOME=/path/to/circle
```

This builds `libssd1322.a`. In your application's Makefile, add `-I <this repo>/include` to `INCLUDE` and `libssd1322.a` to `LIBS`.

## License

GPL-3.0-or-later, the same as Circle.
