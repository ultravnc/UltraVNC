// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//

#pragma once

#include <windows.h>
#include <tchar.h>

struct IMFSinkWriter;

// Records the remote screen to a video file.
// .mp4 -> Media Foundation sink writer with H.264 (supports large/4K desktops,
//         hardware-accelerated on Win8+).
// .avi -> legacy CAVIGenerator (VFW codec picker), kept for compatibility.
// Frames are supplied by the caller at a fixed rate as top-down 32bpp BGRA.
class SessionRecorder
{
public:
	SessionRecorder();
	~SessionRecorder();

	// path must end in .mp4 or .avi; fps >= 1
	bool Start(LPCTSTR path, int width, int height, int fps);
	// Buffer must be width*height*4 bytes, 32bpp, cropped to even dimensions.
	// Row order must match WantsTopDown() (top-down for .mp4, bottom-up for .avi).
	bool AddFrame(const BYTE* bgra);
	// Media Foundation RGB32 is top-down; VFW/AVI codecs want bottom-up.
	bool WantsTopDown() const { return m_useMf; }
	void Stop();

	bool IsRecording() const { return m_recording; }
	const TCHAR* GetLastError() const { return m_error; }
	int GetFrameCount() const { return m_frames; }
	int GetWidth() const { return m_width; }
	int GetHeight() const { return m_height; }

private:
	bool StartMp4(LPCTSTR path, int width, int height, int fps);
	bool StartAvi(LPCTSTR path, int width, int height, int fps);
	bool AddFrameMp4(const BYTE* bgraTopDown);

	void Fail(const TCHAR* reason, long code);

	bool m_recording;
	bool m_useMf;
	bool m_mfStarted;
	bool m_comInited;
	int m_width;
	int m_height;
	int m_fps;
	int m_frames;
	__int64 m_sampleTime;
	TCHAR m_error[512];

	IMFSinkWriter* m_sinkWriter;
	unsigned long m_streamIndex;
	void* m_aviGen; // CAVIGenerator*, opaque to avoid pulling vfw.h into callers
};
