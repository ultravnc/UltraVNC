// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//


// AVIGenerator.cpp: implementation of the CAVIGenerator class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "AVIGenerator.h"

#include <new>

/*#ifdef _DEBUG
#undef THIS_FILE
static char THIS_FILE[]=__FILE__;
#define new DEBUG_NEW
#endif*/

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////


CAVIGenerator::CAVIGenerator()
: m_sFile{}, mypath{}, m_dwRate(30), m_bih{}, m_sError{}, tempbuffer(NULL), m_lFrame(0),
m_pAVIFile(NULL), m_pStream(NULL), m_pStreamCompressed(NULL), m_aviFileInited(false)
{
}

#ifdef _AVIGENERATOR_USE_MFC
CAVIGenerator::CAVIGenerator(LPCSTR sFileName, CView* pView, DWORD dwRate)
: CAVIGenerator()
{
		strcpy_s(m_sFile, sFileName);
		m_dwRate = dwRate;
		MakeExtAvi();
		SetBitmapHeader(pView);
}
#endif

CAVIGenerator::CAVIGenerator(LPCSTR sFileName, LPCSTR sPath, LPBITMAPINFOHEADER lpbih, DWORD dwRate)
: CAVIGenerator()
{
		m_dwRate = dwRate;
		strcpy_s(m_sFile,sPath);
		strcat_s(m_sFile,"\\");
		strcat_s(m_sFile,sFileName);
		MakeExtAvi();
		SetBitmapHeader(lpbih);

		wchar_t appData[1024];
		const DWORD len = GetEnvironmentVariableW(L"APPDATA", appData, _countof(appData));
		const wchar_t subdir[] = L"\\UltraVNC";
		const wchar_t config[] = L"\\codec.cfg";
		if (len && len + _countof(subdir) + _countof(config) - 1 <= _countof(appData)) {
			wcscat_s(appData, subdir);
			if (CreateDirectoryW(appData, NULL)) {
				wcscpy_s(mypath, appData);
			} else if (GetLastError() == ERROR_ALREADY_EXISTS) {
				const DWORD attrs = GetFileAttributesW(appData);
				if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
					wcscpy_s(mypath, appData);
			}
		}
		if (!*mypath)
			MultiByteToWideChar(CP_ACP, 0, sPath, -1, mypath, _countof(mypath) - _countof(config));
		if (*mypath)
			wcscat_s(mypath, config);
}

CAVIGenerator::~CAVIGenerator()
{
	ReleaseEngine();
}

void CAVIGenerator::SetBitmapHeader(LPBITMAPINFOHEADER lpbih)
{
	// checking that bitmap size are multiple of 4
	/*ASSERT(lpbih->biWidth%4==0);
	ASSERT(lpbih->biHeight%4==0);*/

	// copying bitmap info structure.
	// corrected thanks to Lori Gardi
	memcpy(&m_bih,lpbih, sizeof(BITMAPINFOHEADER));
	//m_bih.biHeight=-m_bih.biHeight;
	m_bih.biCompression=BI_RGB;
}

#ifdef _AVIGENERATOR_USE_MFC
void CAVIGenerator::SetBitmapHeader(CView *pView)
{
	ASSERT_VALID(pView);

	////////////////////////////////////////////////
	// Getting screen dimensions
	// Get client geometry 
	CRect rect; 
	pView->GetClientRect(&rect); 
	CSize size(rect.Width(),rect.Height()); 

	/////////////////////////////////////////////////
	// changing size of image so dimension are multiple of 4
	size.cx=(size.cx/4)*4;
	size.cy=(size.cy/4)*4;

	// initialize m_bih
	memset(&m_bih,0, sizeof(BITMAPINFOHEADER));
	// filling bitmap info structure.
	m_bih.biSize=sizeof(BITMAPINFOHEADER);
	m_bih.biWidth=size.cx;
	m_bih.biHeight=size.cy;
	m_bih.biPlanes=1;
	m_bih.biBitCount=24;
	m_bih.biSizeImage=((m_bih.biWidth*m_bih.biBitCount+31)/32 * 4)*m_bih.biHeight; 
	m_bih.biCompression=BI_RGB;		//BI_RGB means BRG in reality
}
#endif

static bool ReadCodecBlock(FILE* file, LPVOID& data, DWORD& size)
{
	if (fread(&size, sizeof(size), 1, file) != 1 || size > 1024 * 1024)
		return false;
	if (!size)
		return true;
	data = malloc(size);
	return data && fread(data, 1, size, file) == size;
}

static bool ReadCodecOptions(const wchar_t* path, AVICOMPRESSOPTIONS& opts)
{
	FILE* file = _wfopen(path, L"rb");
	if (!file)
		return false;
	AVICOMPRESSOPTIONS saved = {};
	LPVOID format = NULL, parms = NULL;
	DWORD formatSize = 0, parmsSize = 0;
	const bool valid = fread(&saved, sizeof(saved), 1, file) == 1 &&
		ReadCodecBlock(file, format, formatSize) && formatSize == saved.cbFormat &&
		ReadCodecBlock(file, parms, parmsSize) && parmsSize == saved.cbParms;
	fclose(file);
	if (!valid) {
		free(format);
		free(parms);
		return false;
	}
	opts = saved;
	opts.lpFormat = format;
	opts.lpParms = parms;
	return true;
}

static void SaveCodecOptions(const wchar_t* path, const AVICOMPRESSOPTIONS& opts)
{
	FILE* file = _wfopen(path, L"wb");
	if (!file)
		return;
	AVICOMPRESSOPTIONS saved = opts;
	saved.lpFormat = saved.lpParms = NULL;
	if (fwrite(&saved, sizeof(saved), 1, file) == 1 &&
		fwrite(&opts.cbFormat, sizeof(opts.cbFormat), 1, file) == 1 &&
		(!opts.cbFormat || fwrite(opts.lpFormat, 1, opts.cbFormat, file) == opts.cbFormat) &&
		fwrite(&opts.cbParms, sizeof(opts.cbParms), 1, file) == 1 && opts.cbParms) {
		fwrite(opts.lpParms, 1, opts.cbParms, file);
	}
	fclose(file);
}

HRESULT CAVIGenerator::InitEngine()
{
	AVISTREAMINFO strHdr; // information for a single stream 
	AVICOMPRESSOPTIONS opts = {};
	AVICOMPRESSOPTIONS FAR * aopts[1] = {&opts};

	char szBuffer[1024]="";
	HRESULT hr;

	ReleaseEngine();
	strcpy_s(m_sError,"Ok");

	// Step 0 : Let's make sure we are running on 1.1 
	DWORD wVer = HIWORD(VideoForWindowsVersion());
	if (wVer < 0x010a)
	{
		 // oops, we are too old, blow out of here 
		strcpy_s(m_sError,"Version of Video for Windows too old. Come on, join the 21th century!");
		ReleaseEngine();
		return S_FALSE;
	}

	tempbuffer = new (std::nothrow) unsigned char[m_bih.biSizeImage];
	if (!tempbuffer) {
		strcpy_s(m_sError, "Could not allocate the AVI frame buffer.");
		ReleaseEngine();
		return E_OUTOFMEMORY;
	}

	// Step 1 : initialize AVI engine
	AVIFileInit();
	m_aviFileInited = true;

	// Step 2 : Open the movie file for writing....
	hr = AVIFileOpenA(&m_pAVIFile,			// Address to contain the new file interface pointer
		       m_sFile,				// Null-terminated string containing the name of the file to open
		       OF_WRITE | OF_CREATE,	    // Access mode to use when opening the file. 
		       NULL);						// use handler determined from file extension.
											// Name your file .avi -> very important

	if (hr != AVIERR_OK)
	{
		sprintf_s(szBuffer,"AVI Engine failed to initialize. Check filename %.800s.",m_sFile);
		strcpy_s(m_sError,szBuffer);
		// Check it succeded.
		switch(hr)
		{
		case AVIERR_BADFORMAT: 
			strcat_s(m_sError,"The file couldn't be read, indicating a corrupt file or an unrecognized format.");
			break;
		case AVIERR_MEMORY:		
			strcat_s(m_sError,"The file could not be opened because of insufficient memory."); 
			break;
		case AVIERR_FILEREAD:
			strcat_s(m_sError,"A disk error occurred while reading the file."); 
			break;
		case AVIERR_FILEOPEN:		
			strcat_s(m_sError,"A disk error occurred while opening the file.");
			break;
		case REGDB_E_CLASSNOTREG:		
			strcat_s(m_sError,"According to the registry, the type of file specified in AVIFileOpen does not have a handler to process it");
			break;
		}

		ReleaseEngine();
		return hr;
	}

	// Fill in the header for the video stream....
	memset(&strHdr, 0, sizeof(strHdr));
	strHdr.fccType                = streamtypeVIDEO;	// video stream type
	strHdr.fccHandler             = 0;
	strHdr.dwScale                = 1;					// should be one for video
	strHdr.dwRate                 = m_dwRate;		    // fps
	strHdr.dwSuggestedBufferSize  = m_bih.biSizeImage;	// Recommended buffer size, in bytes, for the stream.
	SetRect(&strHdr.rcFrame, 0, 0,		    // rectangle for stream
	    (int) m_bih.biWidth,
	    (int) m_bih.biHeight);

	// Step 3 : Create the stream;
	hr = AVIFileCreateStream(m_pAVIFile,		    // file pointer
			         &m_pStream,		    // returned stream pointer
			         &strHdr);	    // stream header

	// Check it succeded.
	if (hr != AVIERR_OK)
	{
		strcpy_s(m_sError,"AVI Stream creation failed. Check Bitmap info.");
		if (hr==AVIERR_READONLY)
		{
			strcat_s(m_sError," Read only file.");
		}
		ReleaseEngine();
		return hr;
	}


	// Step 4: Get codec and infos about codec
	const bool cached = ReadCodecOptions(mypath, opts);
	if (!cached && !AVISaveOptions(NULL, 0, 1, &m_pStream, aopts)) {
		AVISaveOptionsFree(1, aopts);
		strcpy_s(m_sError, "No AVI codec selected.");
		ReleaseEngine();
		return S_FALSE;
	}

	// Step 5:  Create a compressed stream using codec options.
	hr = AVIMakeCompressedStream(&m_pStreamCompressed, 
				m_pStream, 
				&opts, 
				NULL);

	if (cached) {
		free(opts.lpFormat);
		free(opts.lpParms);
	} else if (hr != AVIERR_OK) {
		AVISaveOptionsFree(1, aopts);
	}

	if (hr != AVIERR_OK)
	{
		strcpy_s(m_sError,"AVI Compressed Stream creation failed.");
		
		switch(hr)
		{
		case AVIERR_NOCOMPRESSOR:
			strcat_s(m_sError," A suitable compressor cannot be found.");
				break;
		case AVIERR_MEMORY:
			strcat_s(m_sError," There is not enough memory to complete the operation.");
				break; 
		case AVIERR_UNSUPPORTED:
			strcat_s(m_sError,"Compression is not supported for this type of data. This error might be returned if you try to compress data that is not audio or video.");
			break;
		}

		ReleaseEngine();
		return hr;
	}

	// Step 6 : sets the format of a stream at the specified position
	hr = AVIStreamSetFormat(m_pStreamCompressed, 
					0,			// position
					&m_bih,	    // stream format
					m_bih.biSize +   // format size
					m_bih.biClrUsed * sizeof(RGBQUAD));

	if (!cached) {
		if (hr == AVIERR_OK)
			SaveCodecOptions(mypath, opts);
		AVISaveOptionsFree(1, aopts);
	}
	if (hr != AVIERR_OK)
	{
		strcpy_s(m_sError,"AVI Compressed Stream format setting failed.");
		ReleaseEngine();
		return hr;
	}

	// Step 6 : Initialize step counter
	m_lFrame=0;
	return hr;
}

void CAVIGenerator::ReleaseEngine()
{
	if (m_pStream)
	{
		AVIStreamRelease(m_pStream);
		m_pStream=NULL;
	}

	if (m_pStreamCompressed)
	{
		AVIStreamRelease(m_pStreamCompressed);
		m_pStreamCompressed=NULL;
	}

	if (m_pAVIFile)
	{
		AVIFileRelease(m_pAVIFile);
		m_pAVIFile=NULL;
	}

	// Close engine
	if (m_aviFileInited) {
		AVIFileExit();
		m_aviFileInited = false;
	}
	if (tempbuffer) delete []tempbuffer;
	tempbuffer=NULL;
}
HRESULT CAVIGenerator::AddFrame(BYTE *bmBits)
{
	if (!m_pStreamCompressed || !tempbuffer || !bmBits)
		return AVIERR_BADPARAM;
	HRESULT hr;
	int width=m_bih.biWidth*m_bih.biBitCount/8;
	unsigned char *temp;
	temp=tempbuffer;//+(abs(m_bih.biHeight)-1)*(m_bih.biWidth)*m_bih.biBitCount/8;
	for (int i=0;i<(abs(m_bih.biHeight));i++)
	{
		memcpy(temp,bmBits,width);
		temp+=width;
		bmBits+=width;
	}

	// compress bitmap
	hr = AVIStreamWrite(m_pStreamCompressed,	// stream pointer
		m_lFrame,						// time of this frame
		1,						// number to write
		tempbuffer,					// image buffer
		abs(m_bih.biHeight) * width,	// size of this frame
		AVIIF_KEYFRAME,			// flags....
		NULL,
		NULL);

	// updating frame counter
	if (SUCCEEDED(hr))
		m_lFrame++;

	return hr;
}

void CAVIGenerator::MakeExtAvi()
{
	const size_t len = strlen(m_sFile);
	if (len < 4 || _stricmp(m_sFile + len - 4, ".avi") != 0)
	{
		strcat_s(m_sFile,".avi");
	}
}
