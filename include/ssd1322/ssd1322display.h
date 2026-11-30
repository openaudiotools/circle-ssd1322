//
// ssd1322display.h
//
// SSD1322 4-bit grayscale OLED driver for Circle (4-wire SPI)
// Copyright (C) 2026  Open Audio Tools contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
#ifndef _ssd1322_ssd1322display_h
#define _ssd1322_ssd1322display_h

#include <circle/display.h>
#include <circle/spimaster.h>
#include <circle/gpiopin.h>
#include <circle/types.h>

/// \brief Driver for SSD1322-based 128x64 grayscale OLEDs (e.g. NHD-2.7-12864WDW3-M)
///
/// Uses the CDisplay interface with color model I8, where a raw color is a
/// gray level 0 (off) .. 15 (full brightness). The driver keeps a local
/// 4-bit framebuffer (4 KB). Besides the CDisplay methods, applications that
/// render whole frames can draw into a buffer of their own and push it with
/// WriteFrame(), which is a single SPI transfer.
///
/// \note The init sequence follows the Newhaven reference code for the
///	  NHD-2.7-12864WD panels. Not yet tested on hardware.
class CSSD1322Display : public CDisplay
{
public:
	static const unsigned Width = 128;
	static const unsigned Height = 64;
	static const unsigned FrameBytes = Width * Height / 2;

	static const TRawColor Black = 0;
	static const TRawColor White = 15;

public:
	/// \param pSPIMaster SPI master (4-wire mode)
	/// \param nDCPin GPIO number of the D/C line
	/// \param nResetPin GPIO number of the RES line (active low)
	/// \param nChipSelect SPI chip select (0 or 1)
	/// \param nClockSpeed SPI clock in Hz (SSD1322 allows up to 10 MHz)
	/// \param nCPOL SPI clock polarity
	/// \param nCPHA SPI clock phase
	CSSD1322Display (CSPIMaster *pSPIMaster,
			 unsigned nDCPin, unsigned nResetPin,
			 unsigned nChipSelect = 0, unsigned nClockSpeed = 10000000,
			 unsigned nCPOL = 0, unsigned nCPHA = 0);

	~CSSD1322Display (void);

	/// \brief First controller column (in units of 4 pixels) the panel is wired to
	/// \note The SSD1322 has 480 columns of RAM; 128-pixel panels usually start at 28.
	///	  Must be set before Initialize().
	void SetColumnOffset (unsigned nOffset)	{ m_nColumnOffset = nOffset; }

	/// \brief Rotate by 180 degrees (0 or 180). Must be set before Initialize().
	void SetRotation (unsigned nDegrees)	{ m_nRotation = nDegrees; }

	/// \return Operation successful?
	boolean Initialize (void);

	unsigned GetWidth (void) const		{ return Width; }
	unsigned GetHeight (void) const		{ return Height; }
	unsigned GetDepth (void) const		{ return 4; }

	void On (void);
	void Off (void);

	/// \param ucContrast Segment output current 0..255
	void SetContrast (u8 ucContrast);

	/// \brief Clear the whole display to one gray level
	void Clear (TRawColor nColor = Black);

	/// \brief Set one pixel (writes the 4-pixel column group it belongs to)
	void SetPixel (unsigned nPosX, unsigned nPosY, TRawColor nColor);

	/// \brief Set an area from an array of one byte per pixel (gray level 0..15)
	void SetArea (const TArea &rArea, const void *pPixels,
		      TAreaCompletionRoutine *pRoutine = nullptr,
		      void *pParam = nullptr);

	/// \brief Push a full frame in the controller's native format
	/// \param pFrame FrameBytes bytes, row-major, two pixels per byte,
	///		  left pixel in the high nibble
	boolean WriteFrame (const void *pFrame);

private:
	void HardwareReset (void);

	boolean WriteCommand (u8 ucCommand, const u8 *pParams = nullptr, unsigned nParams = 0);
	boolean WriteData (const void *pData, unsigned nLength);

	/// \brief Write framebuffer rows y1..y2, pixel columns x1..x2 (aligned to 4 pixels)
	boolean Flush (unsigned x1, unsigned x2, unsigned y1, unsigned y2);

private:
	CSPIMaster *m_pSPIMaster;
	unsigned m_nChipSelect;
	unsigned m_nClockSpeed;
	unsigned m_nCPOL;
	unsigned m_nCPHA;
	CGPIOPin m_DCPin;
	CGPIOPin m_ResetPin;

	unsigned m_nColumnOffset;
	unsigned m_nRotation;

	u8 m_Framebuffer[Height][Width / 2];
};

#endif
