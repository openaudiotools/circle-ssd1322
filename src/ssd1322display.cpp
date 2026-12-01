//
// ssd1322display.cpp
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
#include <ssd1322/ssd1322display.h>
#include <circle/timer.h>
#include <circle/util.h>
#include <assert.h>

enum TSSD1322Command : u8
{
	SetColumnAddress	= 0x15,
	WriteRAM		= 0x5C,
	SetRowAddress		= 0x75,
	SetRemap		= 0xA0,
	SetStartLine		= 0xA1,
	SetDisplayOffset	= 0xA2,
	NormalDisplay		= 0xA6,
	SetVDDRegulator		= 0xAB,
	DisplayOff		= 0xAE,
	DisplayOn		= 0xAF,
	SetPhaseLength		= 0xB1,
	SetClockDivider		= 0xB3,
	DisplayEnhancementA	= 0xB4,
	SelectDefaultGrayTable	= 0xB9,
	SetPrechargeVoltage	= 0xBB,
	SetVCOMH		= 0xBE,
	SetContrastCurrent	= 0xC1,
	MasterContrast		= 0xC7,
	SetMuxRatio		= 0xCA,
	SetCommandLock		= 0xFD
};

CSSD1322Display::CSSD1322Display (CSPIMaster *pSPIMaster,
				  unsigned nDCPin, unsigned nResetPin,
				  unsigned nChipSelect, unsigned nClockSpeed,
				  unsigned nCPOL, unsigned nCPHA)
:	CDisplay (I8),
	m_pSPIMaster (pSPIMaster),
	m_pSPIMasterDMA (nullptr),
	m_nChipSelect (nChipSelect),
	m_nClockSpeed (nClockSpeed),
	m_nCPOL (nCPOL),
	m_nCPHA (nCPHA),
	m_DCPin (nDCPin, GPIOModeOutput),
	m_nColumnOffset (28),
	m_nRotation (0),
	m_bBusy (FALSE)
{
	assert (m_pSPIMaster != nullptr);

	m_ResetPin.AssignPin (nResetPin);
	m_ResetPin.SetMode (GPIOModeOutput, FALSE);

	memset (m_Framebuffer, 0, sizeof m_Framebuffer);
}

CSSD1322Display::CSSD1322Display (CSPIMasterDMA *pSPIMaster,
				  unsigned nDCPin, unsigned nResetPin,
				  unsigned nChipSelect, unsigned nClockSpeed,
				  unsigned nCPOL, unsigned nCPHA)
:	CDisplay (I8),
	m_pSPIMaster (nullptr),
	m_pSPIMasterDMA (pSPIMaster),
	m_nChipSelect (nChipSelect),
	m_nClockSpeed (nClockSpeed),
	m_nCPOL (nCPOL),
	m_nCPHA (nCPHA),
	m_DCPin (nDCPin, GPIOModeOutput),
	m_nColumnOffset (28),
	m_nRotation (0),
	m_bBusy (FALSE)
{
	assert (m_pSPIMasterDMA != nullptr);

	m_ResetPin.AssignPin (nResetPin);
	m_ResetPin.SetMode (GPIOModeOutput, FALSE);

	memset (m_Framebuffer, 0, sizeof m_Framebuffer);
}

CSSD1322Display::~CSSD1322Display (void)
{
	Off ();
}

boolean CSSD1322Display::Initialize (void)
{
	HardwareReset ();

	// Remap byte 1: bit 2 = nibble remap, bit 4 = COM scan direction,
	// bit 1 = column address remap. Byte 2: 0x11 = dual COM line mode.
	// Values from the norns matron driver: 0x04 on shields, 0x16 on the CM3 norns.
	const u8 ucRemap = m_nRotation == 180 ? 0x16 : 0x04;

	struct TInitStep
	{
		u8 Command;
		u8 nParams;
		u8 Params[2];
	};

	const TInitStep InitSequence[] =
	{
		{SetCommandLock,	 1, {0x12}},		// unlock (reset default)
		{DisplayOff,		 0, {}},
		{SelectDefaultGrayTable, 0, {}},		// linear gray scale
		{SetClockDivider,	 1, {0x91}},
		{SetMuxRatio,		 1, {Height - 1}},
		{SetDisplayOffset,	 1, {0x00}},
		{SetStartLine,		 1, {0x00}},
		{SetVDDRegulator,	 1, {0x01}},		// internal VDD regulator
		{DisplayEnhancementA,	 2, {0xA0, 0xFD}},
		{SetContrastCurrent,	 1, {0x7F}},
		{MasterContrast,	 1, {0x0F}},
		{SetPhaseLength,	 1, {0xF2}},
		{SetPrechargeVoltage,	 1, {0x1F}},
		{SetVCOMH,		 1, {0x04}},
		{NormalDisplay,		 0, {}},
		{SetRemap,		 2, {ucRemap, 0x11}},
	};

	for (const TInitStep &Step : InitSequence)
	{
		if (!WriteCommand (Step.Command, Step.Params, Step.nParams))
		{
			return FALSE;
		}
	}

	// Clear before switching on, so no stale RAM is ever visible
	Clear ();

	return WriteCommand (DisplayOn);
}

void CSSD1322Display::On (void)
{
	WriteCommand (DisplayOn);
}

void CSSD1322Display::Off (void)
{
	WriteCommand (DisplayOff);
}

void CSSD1322Display::SetContrast (u8 ucContrast)
{
	WriteCommand (SetContrastCurrent, &ucContrast, 1);
}

void CSSD1322Display::Clear (TRawColor nColor)
{
	memset (m_Framebuffer, ToRAM (nColor), sizeof m_Framebuffer);

	Flush (0, Width - 1, 0, Height - 1);
}

void CSSD1322Display::SetPixel (unsigned nPosX, unsigned nPosY, TRawColor nColor)
{
	if (   nPosX >= Width
	    || nPosY >= Height)
	{
		return;
	}

	m_Framebuffer[nPosY][nPosX] = ToRAM (nColor);

	Flush (nPosX, nPosX, nPosY, nPosY);
}

void CSSD1322Display::SetArea (const TArea &rArea, const void *pPixels,
			       TAreaCompletionRoutine *pRoutine, void *pParam)
{
	assert (rArea.x1 <= rArea.x2 && rArea.x2 < Width);
	assert (rArea.y1 <= rArea.y2 && rArea.y2 < Height);
	assert (pPixels != nullptr);

	const u8 *pFrom = (const u8 *) pPixels;
	for (unsigned y = rArea.y1; y <= rArea.y2; y++)
	{
		for (unsigned x = rArea.x1; x <= rArea.x2; x++)
		{
			m_Framebuffer[y][x] = ToRAM (*pFrom++);
		}
	}

	Flush (rArea.x1, rArea.x2, rArea.y1, rArea.y2);

	if (pRoutine)
	{
		(*pRoutine) (pParam);
	}
}

boolean CSSD1322Display::WriteFrame (const void *pFrame)
{
	WaitWhileBusy ();
	CopyFrame (pFrame);

	return Flush (0, Width - 1, 0, Height - 1);
}

boolean CSSD1322Display::StartWriteFrame (const void *pFrame)
{
	if (m_pSPIMasterDMA == nullptr || m_bBusy)
	{
		return FALSE;
	}

	CopyFrame (pFrame);

	// Window and write command are a few bytes: sent polled
	const u8 Cols[] = {(u8) m_nColumnOffset, (u8) (m_nColumnOffset + Width / 2 - 1)};
	const u8 Rows[] = {0, Height - 1};

	if (   !WriteCommand (SetColumnAddress, Cols, sizeof Cols)
	    || !WriteCommand (SetRowAddress, Rows, sizeof Rows)
	    || !WriteCommand (WriteRAM))
	{
		return FALSE;
	}

	// D/C stays high until the transfer is complete: the next command
	// waits for that in WaitWhileBusy()
	m_DCPin.Write (HIGH);

	m_bBusy = TRUE;

	m_pSPIMasterDMA->SetCompletionRoutine (DMACompletionRoutine, this);
	m_pSPIMasterDMA->StartWriteRead (m_nChipSelect, m_Framebuffer, m_RxDiscard, FrameBytes);

	return TRUE;
}

void CSSD1322Display::DMACompletionRoutine (boolean bStatus, void *pParam)
{
	CSSD1322Display *pThis = (CSSD1322Display *) pParam;
	assert (pThis != nullptr);

	// A failed transfer only loses this frame; the next one rewrites
	// the window and the whole RAM
	pThis->m_bBusy = FALSE;
}

void CSSD1322Display::CopyFrame (const void *pFrame)
{
	assert (pFrame != nullptr);

	const u8 *pFrom = (const u8 *) pFrame;
	u8 *pTo = &m_Framebuffer[0][0];
	for (unsigned i = 0; i < FrameBytes; i++)
	{
		*pTo++ = ToRAM (*pFrom++);
	}
}

void CSSD1322Display::WaitWhileBusy (void)
{
	// Cleared by the DMA completion interrupt
	while (m_bBusy)
	{
		// just wait
	}
}

boolean CSSD1322Display::Flush (unsigned x1, unsigned x2, unsigned y1, unsigned y2)
{
	// One controller column address covers 4 segments = 2 pixels (2 bytes)
	unsigned nCol1 = x1 / 2;
	unsigned nCol2 = x2 / 2;

	const u8 Cols[] = {(u8) (m_nColumnOffset + nCol1), (u8) (m_nColumnOffset + nCol2)};
	const u8 Rows[] = {(u8) y1, (u8) y2};

	if (   !WriteCommand (SetColumnAddress, Cols, sizeof Cols)
	    || !WriteCommand (SetRowAddress, Rows, sizeof Rows)
	    || !WriteCommand (WriteRAM))
	{
		return FALSE;
	}

	unsigned nBytesPerRow = (nCol2 - nCol1 + 1) * 2;
	if (nBytesPerRow == Width)
	{
		// Full rows are contiguous in the framebuffer
		return WriteData (m_Framebuffer[y1], nBytesPerRow * (y2 - y1 + 1));
	}

	u8 Buffer[nBytesPerRow * (y2 - y1 + 1)];
	u8 *pTo = Buffer;
	for (unsigned y = y1; y <= y2; y++)
	{
		memcpy (pTo, &m_Framebuffer[y][nCol1 * 2], nBytesPerRow);
		pTo += nBytesPerRow;
	}

	return WriteData (Buffer, sizeof Buffer);
}

void CSSD1322Display::HardwareReset (void)
{
	m_ResetPin.Write (HIGH);
	CTimer::SimpleMsDelay (1);
	m_ResetPin.Write (LOW);
	CTimer::SimpleMsDelay (10);
	m_ResetPin.Write (HIGH);
	CTimer::SimpleMsDelay (100);
}

boolean CSSD1322Display::WriteCommand (u8 ucCommand, const u8 *pParams, unsigned nParams)
{
	WaitWhileBusy ();

	// Command byte with D/C low, its parameters with D/C high
	m_DCPin.Write (LOW);
	if (!WriteSPI (&ucCommand, 1))
	{
		return FALSE;
	}

	if (nParams == 0)
	{
		return TRUE;
	}

	assert (pParams != nullptr);

	return WriteData (pParams, nParams);
}

boolean CSSD1322Display::WriteData (const void *pData, unsigned nLength)
{
	WaitWhileBusy ();

	m_DCPin.Write (HIGH);

	return WriteSPI (pData, nLength);
}

boolean CSSD1322Display::WriteSPI (const void *pData, unsigned nLength)
{
	// Polled on either master; the clock and mode are set every time, in
	// case other devices share the SPI bus
	if (m_pSPIMasterDMA != nullptr)
	{
		m_pSPIMasterDMA->SetClock (m_nClockSpeed);
		m_pSPIMasterDMA->SetMode (m_nCPOL, m_nCPHA);

		return m_pSPIMasterDMA->WriteReadSync (m_nChipSelect, pData, nullptr, nLength)
		       == (int) nLength;
	}

	assert (m_pSPIMaster != nullptr);
	m_pSPIMaster->SetClock (m_nClockSpeed);
	m_pSPIMaster->SetMode (m_nCPOL, m_nCPHA);

	return m_pSPIMaster->Write (m_nChipSelect, pData, nLength) == (int) nLength;
}
