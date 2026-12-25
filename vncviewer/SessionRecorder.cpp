// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//

#include "stdhdrs.h"
#include "SessionRecorder.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <comdef.h>

#include "avilog/avilog/AVIGenerator.h"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

template <class T> static void SafeReleaseMF(T** ppT)
{
	if (*ppT) {
		(*ppT)->Release();
		*ppT = NULL;
	}
}

SessionRecorder::SessionRecorder()
	: m_recording(false), m_useMf(false), m_mfStarted(false), m_comInited(false), m_width(0), m_height(0),
	  m_fps(0), m_frames(0), m_sampleTime(0), m_sinkWriter(NULL),
	  m_streamIndex(0), m_aviGen(NULL)
{
	m_error[0] = 0;
}

SessionRecorder::~SessionRecorder()
{
	Stop();
}

void SessionRecorder::Fail(const TCHAR* reason, long code)
{
	_sntprintf_s(m_error, _countof(m_error), _TRUNCATE, _T("%s (0x%lx)"), reason, (unsigned long)code);
}

bool SessionRecorder::Start(LPCTSTR path, int width, int height, int fps)
{
	if (m_recording) return true;
	m_error[0] = 0;
	m_frames = 0;
	m_sampleTime = 0;
	if (!path || !*path || width < 2 || height < 2 || fps < 1 ||
		(width & ~1) > MAXLONG / 4 / (height & ~1)) {
		Fail(_T("Invalid recorder parameters"), ERROR_INVALID_PARAMETER);
		return false;
	}
	// H.264 requires even dimensions; AVI codecs prefer them too.
	m_width = width & ~1;
	m_height = height & ~1;
	m_fps = fps;

	const TCHAR* ext = _tcsrchr(path, _T('.'));
	m_useMf = !(ext && _tcsicmp(ext, _T(".avi")) == 0);
	bool ok = m_useMf ? StartMp4(path, m_width, m_height, fps)
	                  : StartAvi(path, m_width, m_height, fps);
	if (ok)
		m_recording = true;
	return ok;
}

bool SessionRecorder::StartMp4(LPCTSTR path, int width, int height, int fps)
{
	HRESULT coHr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	m_comInited = SUCCEEDED(coHr);
	if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
		Fail(_T("COM initialization failed"), coHr);
		return false;
	}

	HRESULT hr = MFStartup(MF_VERSION);
	if (FAILED(hr)) { Fail(_T("MFStartup failed"), hr); Stop(); return false; }
	m_mfStarted = true;

	IMFAttributes* attrs = NULL;
	hr = MFCreateAttributes(&attrs, 1);
	if (SUCCEEDED(hr)) {
		attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
		hr = MFCreateSinkWriterFromURL(path, NULL, attrs, &m_sinkWriter);
	}
	SafeReleaseMF(&attrs);
	if (FAILED(hr)) { Fail(_T("Cannot create video file"), hr); Stop(); return false; }

	// Output: H.264, bitrate scaled to resolution (screen content, capped).
	IMFMediaType* outType = NULL;
	hr = MFCreateMediaType(&outType);
	if (SUCCEEDED(hr)) hr = outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	if (SUCCEEDED(hr)) hr = outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
	if (SUCCEEDED(hr)) {
		__int64 bitrate = (__int64)width * height * 3;
		if (bitrate > 25000000) bitrate = 25000000;
		if (bitrate < 1000000) bitrate = 1000000;
		hr = outType->SetUINT32(MF_MT_AVG_BITRATE, (UINT32)bitrate);
	}
	if (SUCCEEDED(hr)) hr = MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, width, height);
	if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
	if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
	if (SUCCEEDED(hr)) hr = outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	if (SUCCEEDED(hr)) hr = m_sinkWriter->AddStream(outType, &m_streamIndex);
	SafeReleaseMF(&outType);
	if (FAILED(hr)) { Fail(_T("Cannot configure H.264 encoder"), hr); Stop(); return false; }

	// Input: 32bpp top-down BGRA.
	IMFMediaType* inType = NULL;
	hr = MFCreateMediaType(&inType);
	if (SUCCEEDED(hr)) hr = inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
	if (SUCCEEDED(hr)) hr = inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
	if (SUCCEEDED(hr)) hr = MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, width, height);
	if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
	if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
	if (SUCCEEDED(hr)) hr = inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	if (SUCCEEDED(hr)) hr = inType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
	if (SUCCEEDED(hr)) hr = m_sinkWriter->SetInputMediaType(m_streamIndex, inType, NULL);
	SafeReleaseMF(&inType);
	if (FAILED(hr)) { Fail(_T("Encoder rejected RGB32 input"), hr); Stop(); return false; }

	hr = m_sinkWriter->BeginWriting();
	if (FAILED(hr)) { Fail(_T("Cannot start video writer"), hr); Stop(); return false; }
	return true;
}

bool SessionRecorder::StartAvi(LPCTSTR path, int width, int height, int fps)
{
	TCHAR dirT[MAX_PATH], nameT[MAX_PATH];
	if (_tcslen(path) >= _countof(dirT)) {
		Fail(_T("AVI output path is too long"), ERROR_FILENAME_EXCED_RANGE);
		return false;
	}
	_tcscpy_s(dirT, path);
	TCHAR* slash = _tcsrchr(dirT, _T('\\'));
	if (slash) {
		_tcscpy_s(nameT, slash + 1);
		*slash = 0;
	} else {
		_tcscpy_s(nameT, path);
		_tcscpy_s(dirT, _T("."));
	}
	char dir[MAX_PATH], name[MAX_PATH];
	if (WideCharToMultiByte(CP_ACP, 0, dirT, -1, dir, sizeof(dir), NULL, NULL) <= 0 ||
		WideCharToMultiByte(CP_ACP, 0, nameT, -1, name, sizeof(name), NULL, NULL) <= 0) {
		Fail(_T("Cannot convert AVI path"), ::GetLastError());
		return false;
	}

	BITMAPINFOHEADER bih = {};
	bih.biSize = sizeof(BITMAPINFOHEADER);
	bih.biWidth = width;
	bih.biHeight = height; // bottom-up
	bih.biPlanes = 1;
	bih.biBitCount = 32;
	bih.biCompression = BI_RGB;
	bih.biSizeImage = width * height * 4;

	CAVIGenerator* gen = new CAVIGenerator(name, dir, &bih, fps);
	HRESULT hr = gen->InitEngine();
	if (FAILED(hr) || hr == S_FALSE) {
		_sntprintf_s(m_error, _countof(m_error), _TRUNCATE, _T("AVI init failed: %hs"), gen->GetLastErrorMessage());
		delete gen;
		return false;
	}
	m_aviGen = gen;
	return true;
}

bool SessionRecorder::AddFrame(const BYTE* bgra)
{
	if (!m_recording || !bgra) return false;
	if (!m_useMf) {
		HRESULT hr = ((CAVIGenerator*)m_aviGen)->AddFrame((BYTE*)bgra);
		if (FAILED(hr)) {
			Fail(_T("AVI write failed"), hr);
			return false;
		}
		m_frames++;
		return true;
	}
	return AddFrameMp4(bgra);
}

bool SessionRecorder::AddFrameMp4(const BYTE* bgra)
{
	const DWORD size = (DWORD)m_width * m_height * 4;
	IMFMediaBuffer* buffer = NULL;
	IMFSample* sample = NULL;

	HRESULT hr = MFCreateMemoryBuffer(size, &buffer);
	if (SUCCEEDED(hr)) {
		BYTE* dst = NULL;
		hr = buffer->Lock(&dst, NULL, NULL);
		if (SUCCEEDED(hr)) {
			memcpy(dst, bgra, size);
			buffer->Unlock();
			hr = buffer->SetCurrentLength(size);
		}
	}
	if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
	if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer);
	SafeReleaseMF(&buffer);
	if (SUCCEEDED(hr)) {
		const LONGLONG duration = 10000000 / m_fps;
		hr = sample->SetSampleTime(m_sampleTime);
		if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(duration);
		if (SUCCEEDED(hr)) {
			m_sampleTime += duration;
			hr = m_sinkWriter->WriteSample(m_streamIndex, sample);
		}
	}
	SafeReleaseMF(&sample);
	if (FAILED(hr)) {
		Fail(_T("Video write failed"), hr);
		return false;
	}
	m_frames++;
	return true;
}

void SessionRecorder::Stop()
{
	if (m_useMf) {
		if (m_sinkWriter) {
			if (m_recording)
				m_sinkWriter->Finalize();
			SafeReleaseMF(&m_sinkWriter);
		}
		if (m_mfStarted) {
			MFShutdown();
			m_mfStarted = false;
		}
		if (m_comInited) {
			CoUninitialize();
			m_comInited = false;
		}
	} else if (m_aviGen) {
		delete (CAVIGenerator*)m_aviGen;
		m_aviGen = NULL;
	}
	m_recording = false;
}
