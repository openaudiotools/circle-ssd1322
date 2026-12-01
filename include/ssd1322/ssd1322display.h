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
#include <circle/spimasterdma.h>
#include <circle/synchronize.h>
#include <circle/gpiopin.h>
#include <circle/types.h>

/// \brief Driver for the NHD-2.7-12864WDW3-M 128x64 grayscale OLED (SSD1322)
///
/// This is the display of the monome norns and norns shields. On this panel
/// every pixel is driven by two adjacent SSD1322 segments, so one pixel is
/// one byte in controller RAM (the gray level in both nibbles), and the
/// panel occupies controller columns 28..91. The init sequence and these
/// values follow the norns matron driver (matron/src/hardware/screen/ssd1322.cc).
///
/// Uses the CDisplay interface with color model I8, where a raw color is a
/// gray level 0 (off) .. 15 (full brightness).
///
/// With a CSPIMasterDMA, StartWriteFrame() sends a frame by DMA and returns
/// at once; commands and the other methods stay polled and first wait for a
/// running frame transfer to finish.
class CSSD1322Display : public CDisplay
{
public:
	static const unsigned Width = 128;
	static const unsigned Height = 64;
	static const unsigned FrameBytes = Width * Height;	///< one byte per pixel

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

	/// \brief Same, with an SPI master that can send frames by DMA
	/// \note The completion interrupt runs on core 0, so call
	///	  StartWriteFrame() from core 0 too.
	CSSD1322Display (CSPIMasterDMA *pSPIMaster,
			 unsigned nDCPin, unsigned nResetPin,
			 unsigned nChipSelect = 0, unsigned nClockSpeed = 10000000,
			 unsigned nCPOL = 0, unsigned nCPHA = 0);

	~CSSD1322Display (void);

	/// \brief First controller column address (4 segments each) of the panel
	/// \note Default 28. Must be set before Initialize().
	void SetColumnOffset (unsigned nOffset)	{ m_nColumnOffset = nOffset; }

	/// \brief Rotate by 180 degrees (0 or 180). Must be set before Initialize().
	/// \note 0 is the orientation of norns shields (remap 0x04), 180 the one
	///	  of the original CM3 norns (remap 0x16).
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

	/// \brief Set one pixel (writes the 2-pixel column it belongs to)
	void SetPixel (unsigned nPosX, unsigned nPosY, TRawColor nColor);

	/// \brief Set an area from an array of one byte per pixel (gray level 0..15)
	void SetArea (const TArea &rArea, const void *pPixels,
		      TAreaCompletionRoutine *pRoutine = nullptr,
		      void *pParam = nullptr);

	/// \brief Push a full frame and wait until it is sent
	/// \param pFrame FrameBytes bytes, row-major, one gray level (0..15) per byte
	boolean WriteFrame (const void *pFrame);

	/// \brief Start sending a full frame by DMA and return at once
	/// \param pFrame FrameBytes bytes, row-major, one gray level (0..15) per byte;
	///	   copied, so it may be changed as soon as this returns
	/// \return FALSE if the previous frame is still being sent (nothing is
	///	    changed then; try again later), or without a CSPIMasterDMA
	boolean StartWriteFrame (const void *pFrame);

	/// \return TRUE while a frame started with StartWriteFrame() is being sent
	boolean IsBusy (void) const		{ return m_bBusy; }

private:
	void HardwareReset (void);

	void CopyFrame (const void *pFrame);
	void WaitWhileBusy (void);
	static void DMACompletionRoutine (boolean bStatus, void *pParam);

	boolean WriteCommand (u8 ucCommand, const u8 *pParams = nullptr, unsigned nParams = 0);
	boolean WriteData (const void *pData, unsigned nLength);
	boolean WriteSPI (const void *pData, unsigned nLength);	// polled

	/// \brief Write framebuffer rows y1..y2, pixel columns x1..x2 (aligned to 2 pixels)
	boolean Flush (unsigned x1, unsigned x2, unsigned y1, unsigned y2);

	static u8 ToRAM (TRawColor nColor)	{ return (nColor & 0x0F) * 0x11; }

private:
	CSPIMaster *m_pSPIMaster;		// one of these two is set
	CSPIMasterDMA *m_pSPIMasterDMA;
	unsigned m_nChipSelect;
	unsigned m_nClockSpeed;
	unsigned m_nCPOL;
	unsigned m_nCPHA;
	CGPIOPin m_DCPin;
	CGPIOPin m_ResetPin;

	unsigned m_nColumnOffset;
	unsigned m_nRotation;

	volatile boolean m_bBusy;		// DMA frame transfer running

	// Controller format: gray level in both nibbles. Cache-line aligned,
	// because it is a DMA source.
	u8 m_Framebuffer[Height][Width] CACHE_ALIGN;

	// The SPI DMA always receives as many bytes as it sends
	DMA_BUFFER (u8, m_RxDiscard, FrameBytes);
};

#endif
