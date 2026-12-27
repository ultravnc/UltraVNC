// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//


// VeNCrypt authentication with TLS encrypted transport

#include "ClientConnection.h"
#include "ViewerText.h"
#include "Exception.h"
#include "AuthDialog.h"
#include "rfb.h"
#include "common/SaslWire.h"
#include "common/ScramSha256.h"
#include "common/ChannelBinding.h"

#define SECURITY_WIN32
#include <security.h>
#include <winternl.h>
#define SCHANNEL_USE_BLACKLISTS
#include <schannel.h>
#include <cryptuiapi.h>
#include <commctrl.h>
#include <wincrypt.h>
#include <shlwapi.h>

#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "cryptui.lib")

// Dynamicly sized I/O buffers

struct DynBuffer
{
	static const int CapacityStep = 1024;

	BYTE		*buffer;
	DWORD		pos, size, capacity;

	DynBuffer() : buffer(0), pos(0), size(0), capacity(0) { }
	~DynBuffer()
	{
		delete [] buffer;
	}

	BYTE *EnsureFree(DWORD avail)
	{
		if (pos > 0 && pos == size)
			pos = size = 0;
		if (pos > 0 && size + avail > capacity)
		{
			size -= pos;
			memcpy(buffer, buffer + pos, size);
			pos = 0;
		}
		if (size + avail > capacity)
		{
			capacity = (size + avail + CapacityStep - 1) & -CapacityStep;
			BYTE *prev = buffer;
			buffer = new BYTE[capacity];
			memcpy(buffer, prev, size);
			delete [] prev;
		}
		return buffer + size;
	}

	inline BYTE *GetHead() { return buffer + pos; }

	inline BYTE *GetTail() { return buffer + size; }

	inline int GetAvailable() { return maximum(size - pos, 0); }

	inline int GetFree() { return maximum(capacity - size, 0); }
};

// Schannel based TLS wrapper implemented as a "Sans I/O" protocol

struct TLSSession
{
	enum State
	{
		StateNew = 0,
		StateClosed = 1,
		StateHandshakeStart = 2,
		StatePostHandshake = 8,
		StateShutdown = 9,
	};

	State			state;
	wchar_t			*hostName;
	bool			isServer;
	PCCERT_CONTEXT	pLocalCert, pRemoteCert;
	DWORD			contextReq;
	CredHandle		hCredentials;
	CtxtHandle		hContext;
	SecBufferDesc	inDesc, outDesc;
	SecBuffer		inBuffers[5], outBuffers[5];
	SecPkgContext_StreamSizes tlsSizes;
	char			lastError[1024];
	wchar_t			lastErrorWide[1024] = {};
	HRESULT			lastErrorCode = S_OK;
	wchar_t			cipherSuite[128] = {};
	bool			modernCredentials;

	TLSSession() : state(StateNew), hostName(nullptr), isServer(false), pLocalCert(NULL), pRemoteCert(NULL), contextReq(0), modernCredentials(false)
	{ 
		SecInvalidateHandle(&hCredentials);
		SecInvalidateHandle(&hContext);
		inDesc.ulVersion = SECBUFFER_VERSION;
		inDesc.cBuffers = _countof(inBuffers);
		inDesc.pBuffers = inBuffers;
		memset(inBuffers, 0, sizeof(inBuffers));
		outDesc.ulVersion = SECBUFFER_VERSION;
		outDesc.cBuffers = _countof(outBuffers);
		outDesc.pBuffers = outBuffers;
		memset(outBuffers, 0, sizeof(outBuffers));
	}

	TLSSession(TLSSession& from)
	{
		memcpy(this, &from, sizeof(TLSSession));
		inDesc.pBuffers = inBuffers;
		outDesc.pBuffers = outBuffers;
		SecInvalidateHandle(&from.hContext);
		SecInvalidateHandle(&from.hCredentials);
		from.pLocalCert = from.pRemoteCert = NULL;
	}

	~TLSSession()
	{
		if (SecIsValidHandle(&hContext))
			DeleteSecurityContext(&hContext);
		if (SecIsValidHandle(&hCredentials))
			FreeCredentialsHandle(&hCredentials);
		if (pLocalCert)
			CertFreeCertificateContext(pLocalCert);
		if (pRemoteCert)
			CertFreeCertificateContext(pRemoteCert);
	}

	void Init(TCHAR *_hostName, bool _isServer = false, PCERT_CONTEXT _pLocalCert = NULL)
	{
		static wchar_t wHostName[MAX_HOST_NAME_LEN];
		if (_hostName) wcsncpy_s(wHostName, _hostName, MAX_HOST_NAME_LEN); else wHostName[0]=0;
		hostName = wHostName;
		isServer = _isServer;
		pLocalCert = _pLocalCert;
		state = StateHandshakeStart;
	}

	bool IsReady() { return state >= StatePostHandshake; }

	bool Handshake(DynBuffer &inbuf, DynBuffer &outbuf)
	{
		HRESULT hr;
		DWORD contextAttr;

		if (state == StateClosed)
			return SetLastError("Connection closed");
		if (contextReq == 0)
		{
			contextReq = ISC_REQ_REPLAY_DETECT | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_CONFIDENTIALITY
				| ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_EXTENDED_ERROR | ISC_REQ_STREAM;
		}
		if (!SecIsValidHandle(&hCredentials))
		{
			SCHANNEL_CRED cred = { 0 };
			cred.dwVersion = SCHANNEL_CRED_VERSION;
			cred.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION;
			cred.grbitEnabledProtocols = isServer ? SP_PROT_TLS1_2_SERVER : SP_PROT_TLS1_2_CLIENT;
			if (pLocalCert)
			{
				cred.cCreds = 1;
				cred.paCred = &pLocalCert;
				contextReq |= ISC_REQ_USE_SUPPLIED_CREDS;
			}
			if (TRUE) // SCH_CREDENTIALS is available on Windows 10 1809+ / Server 2019+
			{
				SCH_CREDENTIALS newCred = { 0 };
				TLS_PARAMETERS params = { 0 };
				newCred.dwVersion = SCH_CREDENTIALS_VERSION;
				newCred.cCreds = cred.cCreds;
				newCred.paCred = cred.paCred;
				newCred.dwFlags = cred.dwFlags | SCH_USE_STRONG_CRYPTO;
				newCred.cTlsParameters = 1;
				newCred.pTlsParameters = &params;
				// Disable only legacy protocols; let Schannel negotiate TLS 1.2 or 1.3.
				if (isServer)
					params.grbitDisabledProtocols =
						SP_PROT_SSL2_SERVER |
						SP_PROT_SSL3_SERVER |
						SP_PROT_TLS1_0_SERVER |
						SP_PROT_TLS1_1_SERVER;
				else
					params.grbitDisabledProtocols =
						SP_PROT_SSL2_CLIENT |
						SP_PROT_SSL3_CLIENT |
						SP_PROT_TLS1_0_CLIENT |
						SP_PROT_TLS1_1_CLIENT;
				hr = AcquireCredentialsHandleW(NULL, UNISP_NAME, (isServer ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND), NULL,
					&newCred, NULL, NULL, &hCredentials, NULL);
				modernCredentials = SUCCEEDED(hr);
			}
			else hr = -1;
			if (FAILED(hr))
			{
				hr = AcquireCredentialsHandleW(NULL, UNISP_NAME, (isServer ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND), NULL,
					&cred, NULL, NULL, &hCredentials, NULL);
				modernCredentials = false;
			}
			if (FAILED(hr))
				return SetLastError("AcquireCredentialsHandleW failed", hr);
		}
		bool done = false;
		while (!done)
		{
			PSecBufferDesc pIn = NULL;
			if (inbuf.size > 0)
			{
				inBuffers[0].BufferType = SECBUFFER_TOKEN;
				inBuffers[0].pvBuffer = inbuf.GetHead();
				inBuffers[0].cbBuffer = inbuf.GetAvailable();
				pIn = &inDesc;
			}
			bool initialClientCall = !isServer && !SecIsValidHandle(&hContext) && pIn == NULL;
			if (isServer)
				hr = AcceptSecurityContext(&hCredentials, SecIsValidHandle(&hContext) ? &hContext : NULL, pIn, contextReq,
					SECURITY_NATIVE_DREP, &hContext, &outDesc, &contextAttr, NULL);
			else
				hr = InitializeSecurityContextW(&hCredentials, SecIsValidHandle(&hContext) ? &hContext : NULL, hostName, contextReq, 0,
					SECURITY_NATIVE_DREP, pIn, 0, &hContext, &outDesc, &contextAttr, NULL);
			if (hr == SEC_E_INCOMPLETE_MESSAGE)
			{
				memset(inBuffers, 0, sizeof(inBuffers));
				break;
			}
			if (hr == SEC_E_INVALID_TOKEN && modernCredentials && initialClientCall)
			{
				if (SecIsValidHandle(&hContext))
				{
					DeleteSecurityContext(&hContext);
					SecInvalidateHandle(&hContext);
				}
				FreeCredentialsHandle(&hCredentials);
				SecInvalidateHandle(&hCredentials);
				SCHANNEL_CRED legacyCred = { 0 };
				legacyCred.dwVersion = SCHANNEL_CRED_VERSION;
				legacyCred.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION;
				legacyCred.grbitEnabledProtocols = isServer ? SP_PROT_TLS1_2_SERVER : SP_PROT_TLS1_2_CLIENT;
				if (pLocalCert)
				{
					legacyCred.cCreds = 1;
					legacyCred.paCred = &pLocalCert;
				}
				hr = AcquireCredentialsHandleW(NULL, UNISP_NAME, (isServer ? SECPKG_CRED_INBOUND : SECPKG_CRED_OUTBOUND), NULL,
					&legacyCred, NULL, NULL, &hCredentials, NULL);
				if (FAILED(hr))
					return SetLastError("AcquireCredentialsHandleW failed", hr);
				modernCredentials = false;
				for (DWORD i = 0; i < outDesc.cBuffers; i++)
					if (outBuffers[i].pvBuffer)
						FreeContextBuffer(outBuffers[i].pvBuffer);
				memset(outBuffers, 0, sizeof(outBuffers));
				continue;
			}
			inbuf.size = 0;
			if (FAILED(hr))
				return SetLastError(isServer ? "AcceptSecurityContext failed" : "InitializeSecurityContextW failed", hr);
			for (DWORD i = 0; i < inDesc.cBuffers; i++)
			{
				if (inBuffers[i].cbBuffer > 0 && inBuffers[i].BufferType == SECBUFFER_EXTRA)
				{
					BYTE *dst = inbuf.EnsureFree(inBuffers[i].cbBuffer);
					memcpy(dst, inBuffers[i].pvBuffer, inBuffers[i].cbBuffer);
					inbuf.size += inBuffers[i].cbBuffer;
				}
			}
			memset(inBuffers, 0, sizeof(inBuffers));
			for (DWORD i = 0; i < outDesc.cBuffers; i++)
			{
				if (outBuffers[i].cbBuffer > 0)
				{
					if (outBuffers[i].BufferType == SECBUFFER_TOKEN)
					{
						BYTE *dst = outbuf.EnsureFree(outBuffers[i].cbBuffer);
						memcpy(dst, outBuffers[i].pvBuffer, outBuffers[i].cbBuffer);
						outbuf.size += outBuffers[i].cbBuffer;
					}
					FreeContextBuffer(outBuffers[i].pvBuffer);
				}
			}
			memset(outBuffers, 0, sizeof(outBuffers));
			switch (hr)
			{
			case SEC_I_CONTINUE_NEEDED:
				// do nothing
				break;
			case SEC_E_OK:
				hr = QueryContextAttributes(&hContext, SECPKG_ATTR_STREAM_SIZES, &tlsSizes);
				if (FAILED(hr))
					return SetLastError("QueryContextAttributes failed", hr);
				if(tlsSizes.cBuffers > _countof(inBuffers) || tlsSizes.cBuffers > _countof(outBuffers))
					return SetLastError("Not enough I/O buffers");
				inDesc.cBuffers = tlsSizes.cBuffers;
				outDesc.cBuffers = tlsSizes.cBuffers;
				QueryContextAttributes(&hContext, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &pRemoteCert);
				state = StatePostHandshake;
				done = true;
				{
					SecPkgContext_CipherInfo cipherInfo;
					SecPkgContext_ConnectionInfo connInfo;
					if (QueryContextAttributes(&hContext, SECPKG_ATTR_CIPHER_INFO, &cipherInfo) == S_OK)
					{
						vnclog.Print(0, _T("TLSSession: Using %ls (0x%X) ciphersuite\n"), cipherInfo.szCipherSuite, cipherInfo.dwCipherSuite);
						wcsncpy_s(cipherSuite, _countof(cipherSuite), cipherInfo.szCipherSuite, _TRUNCATE);
					}
					if (QueryContextAttributes(&hContext, SECPKG_ATTR_CONNECTION_INFO, &connInfo) == S_OK)
						vnclog.Print(0, _T("TLSSession: %s using %s cipher with %s hash and %s key-exchange\n"), GetAlgName(connInfo.dwProtocol), 
							GetAlgName(connInfo.aiCipher), GetAlgName(connInfo.aiHash), GetAlgName(connInfo.aiExch));
				}
				break;
			case SEC_I_CONTEXT_EXPIRED:
				state = StateShutdown;
				return SetLastError("Handshake aborted", hr);
			default:
				return SetLastError("Handshake cannot be completed", hr);
			}
			if (inbuf.size == 0)
				break;
		}
		return true;
	}

	bool Send(BYTE *pDataBuffer, int nDataLen, DynBuffer &outbuf)
	{
		if (state == StateClosed || !SecIsValidHandle(&hContext))
			return SetLastError("Connection closed");
		int cnt = (nDataLen + tlsSizes.cbMaximumMessage - 1) / tlsSizes.cbMaximumMessage;
		outbuf.EnsureFree(tlsSizes.cbHeader * cnt + nDataLen + tlsSizes.cbTrailer * cnt);
		for (int i = 0; i < nDataLen; i += tlsSizes.cbMaximumMessage)
		{
			int size = minimum(nDataLen - i, (int)tlsSizes.cbMaximumMessage);
			BYTE *dst = outbuf.EnsureFree(tlsSizes.cbHeader + size + tlsSizes.cbTrailer);
			outBuffers[0].BufferType = SECBUFFER_STREAM_HEADER;
			outBuffers[0].pvBuffer = dst;
			outBuffers[0].cbBuffer = tlsSizes.cbHeader;
			dst += tlsSizes.cbHeader;
			outBuffers[1].BufferType = SECBUFFER_DATA;
			outBuffers[1].pvBuffer = dst;
			outBuffers[1].cbBuffer = size;
			memcpy(dst, pDataBuffer + i, size);
			dst += size;
			outBuffers[2].BufferType = SECBUFFER_STREAM_TRAILER;
			outBuffers[2].pvBuffer = dst;
			outBuffers[2].cbBuffer = tlsSizes.cbTrailer;
			for (DWORD i = 3; i < inDesc.cBuffers; i++)
				outBuffers[i].BufferType = SECBUFFER_EMPTY;
			HRESULT hr = EncryptMessage(&hContext, 0, &outDesc, 0);
			if (FAILED(hr))
				return SetLastError("EncryptMessage failed", hr);
			// use cbBuffer sizes as returned by EncryptMessage in buffers, not original sizes from tlsSizes
			outbuf.size += outBuffers[0].cbBuffer + outBuffers[1].cbBuffer + outBuffers[2].cbBuffer;
			memset(outBuffers, 0, sizeof(outBuffers));
		}
		return true;
	}

	bool Receive(DynBuffer &inbuf, DynBuffer &plainbuf, DynBuffer &outbuf)
	{
		if (state == StateClosed || !SecIsValidHandle(&hContext))
			return SetLastError("Connection closed");
		if (state == StateHandshakeStart && inbuf.size > 0)
		{
			if (!Handshake(inbuf, outbuf))
				return false;
			if (!IsReady() || outbuf.GetAvailable() > 0)
				return true;
		}
		bool done = false;
		while (!done && inbuf.size > 0)
		{
			inBuffers[0].BufferType = SECBUFFER_DATA;
			inBuffers[0].pvBuffer = inbuf.GetHead();
			inBuffers[0].cbBuffer = inbuf.GetAvailable();
			HRESULT hr = DecryptMessage(&hContext, &inDesc, 0, NULL);
			if (hr == SEC_E_INCOMPLETE_MESSAGE)
			{
				memset(inBuffers, 0, sizeof(inBuffers));
				return true;
			}
			if (hr == SEC_E_INVALID_HANDLE) // session on hContext already closed
				break;
			if (FAILED(hr))
				return SetLastError("DecryptMessage failed", hr);
			inbuf.size = 0;
			for (DWORD i = 0; i < inDesc.cBuffers; i++)
			{
				if (inBuffers[i].cbBuffer > 0)
				{
					if (inBuffers[i].BufferType == SECBUFFER_DATA)
					{
						BYTE *dst = plainbuf.EnsureFree(inBuffers[i].cbBuffer);
						memcpy(dst, inBuffers[i].pvBuffer, inBuffers[i].cbBuffer);
						plainbuf.size += inBuffers[i].cbBuffer;
					}
					else if (inBuffers[i].BufferType == SECBUFFER_EXTRA)
					{
						BYTE *dst = inbuf.EnsureFree(inBuffers[i].cbBuffer);
						void *src = inBuffers[i].pvBuffer;
						if (!src) 
							src = inbuf.buffer + inBuffers[0].cbBuffer - inBuffers[i].cbBuffer;
						memcpy(dst, src, inBuffers[i].cbBuffer);
						inbuf.size += inBuffers[i].cbBuffer;
					}
				}
			}
			memset(inBuffers, 0, sizeof(inBuffers));
			switch (hr)
			{
			case SEC_E_OK:
				break;
			case SEC_I_RENEGOTIATE:
				state = StateHandshakeStart;
				if (!Handshake(inbuf, outbuf))
					return false;
				done = true;
				break;
			case SEC_I_CONTEXT_EXPIRED:
				state = StateShutdown;
				done = true;
				break;
			default:
				return SetLastError("Unexpected DecryptMessage result", hr);
			}
		}
		return true;
	}

	bool Shutdown(DynBuffer& outbuf)
	{
		HRESULT hr;
		DWORD contextAttr;
		DWORD type = SCHANNEL_SHUTDOWN;

		inBuffers[0].BufferType = SECBUFFER_TOKEN;
		inBuffers[0].pvBuffer = &type;
		inBuffers[0].cbBuffer = sizeof(type);
		// note: passing more than one input buffer fails w/ SEC_E_INVALID_TOKEN (&H80090308)
		inDesc.cBuffers = 1; 
		hr = ApplyControlToken(&hContext, &inDesc);
		inDesc.cBuffers = tlsSizes.cBuffers;
		if (FAILED(hr))
			return SetLastError("ApplyControlToken failed", hr);
		outBuffers[0].BufferType = SECBUFFER_TOKEN;
		if (isServer)
			hr = AcceptSecurityContext(&hCredentials, &hContext, NULL, contextReq,
					SECURITY_NATIVE_DREP, &hContext, &outDesc, &contextAttr, NULL);
		else
			hr = InitializeSecurityContextW(&hCredentials, &hContext, hostName, contextReq, 0,
					SECURITY_NATIVE_DREP, NULL, 0, &hContext, &outDesc, &contextAttr, NULL);
		if (FAILED(hr))
			return SetLastError(isServer ? "AcceptSecurityContext failed" : "InitializeSecurityContextW failed", hr);
		memset(inBuffers, 0, sizeof(inBuffers));
		for (DWORD i = 0; i < outDesc.cBuffers; i++)
		{
			if (outBuffers[i].cbBuffer > 0)
			{
				if (outBuffers[i].BufferType == SECBUFFER_TOKEN)
				{
					BYTE *dst = outbuf.EnsureFree(outBuffers[i].cbBuffer);
					memcpy(dst, outBuffers[i].pvBuffer, outBuffers[i].cbBuffer);
					outbuf.size += outBuffers[i].cbBuffer;
				}
				FreeContextBuffer(outBuffers[i].pvBuffer);
			}
		}
		memset(outBuffers, 0, sizeof(outBuffers));
		return true;
	}

	bool ValidateRemoteCertificate()
	{
		bool isvalid = false;
		std::wstring host = hostName ? hostName : L"";
		PCCERT_CHAIN_CONTEXT pChainContext = NULL;
		CERT_CHAIN_PARA chainParams = { 0 };
		CERT_CHAIN_POLICY_PARA policyPara = { 0 };
		CERT_CHAIN_POLICY_STATUS policyStatus = { 0 };
		HTTPSPolicyCallbackData httpsPolicy = { 0 };

		chainParams.cbSize = sizeof(chainParams);
		if (!CertGetCertificateChain(NULL, pRemoteCert, NULL, NULL, &chainParams, CERT_CHAIN_REVOCATION_CHECK_CHAIN, 0, &pChainContext))
		{
			SetLastError("CertGetCertificateChain failed", HRESULT_FROM_WIN32(GetLastError()));
			goto Exit;
		}
		if (pChainContext->cChain == 0)
		{
			SetLastError(NULL, CERT_E_CHAINING);
			goto Exit;
		}
		httpsPolicy.cbSize = sizeof(httpsPolicy);
		httpsPolicy.dwAuthType = (isServer ? AUTHTYPE_CLIENT : AUTHTYPE_SERVER);
		httpsPolicy.pwszServerName = (isServer ? NULL : (WCHAR *)host.c_str());
		policyPara.cbSize = sizeof(policyPara);
		policyPara.pvExtraPolicyPara = &httpsPolicy;
		policyStatus.cbSize = sizeof(policyStatus);
		if (!CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, pChainContext, &policyPara, &policyStatus))
		{
			SetLastError("CertVerifyCertificateChainPolicy failed", HRESULT_FROM_WIN32(GetLastError()));
			goto Exit;
		}
		if (FAILED(policyStatus.dwError))
		{
			SetLastError(NULL, policyStatus.dwError);
			goto Exit;
		}
		isvalid = true;
	Exit:
		if (pChainContext)
			CertFreeCertificateChain(pChainContext);
		return isvalid;
	}

private:
	static std::wstring toWide(const char *src)
	{
		std::wstring dst(strlen(src), L' ');
		dst.resize(mbstowcs(&dst[0], src, strlen(src)));
		return dst;
	}

	char *GetAlgName(ALG_ID algId)
	{
		switch (algId)
		{
		case SP_PROT_SSL2_SERVER:	return "SSL2_SERVER";
		case SP_PROT_SSL2_CLIENT:	return "SSL2_CLIENT";
		case SP_PROT_SSL3_SERVER:	return "SSL3_SERVER";
		case SP_PROT_SSL3_CLIENT:	return "SSL3_CLIENT";
		case SP_PROT_TLS1_0_SERVER:	return "TLS1_0_SERVER";
		case SP_PROT_TLS1_0_CLIENT:	return "TLS1_0_CLIENT";
		case SP_PROT_TLS1_1_SERVER:	return "TLS1_1_SERVER";
		case SP_PROT_TLS1_1_CLIENT:	return "TLS1_1_CLIENT";
		case SP_PROT_TLS1_2_SERVER:	return "TLS1_2_SERVER";
		case SP_PROT_TLS1_2_CLIENT:	return "TLS1_2_CLIENT";
		case SP_PROT_TLS1_3_SERVER:	return "TLS1_3_SERVER";
		case SP_PROT_TLS1_3_CLIENT:	return "TLS1_3_CLIENT";
		case CALG_RC2:				return "RC2";
		case CALG_RC4:				return "RC4";
		case CALG_DES:				return "DES";
		case CALG_3DES:				return "3DES";
		case CALG_AES_128:			return "AES_128";
		case CALG_AES_192:			return "AES_192";
		case CALG_AES_256:			return "AES_256";
		case CALG_MD2:				return "MD2";
		case CALG_MD5:				return "MD5";
		case CALG_SHA1:				return "SHA1";
		case CALG_SHA_256:			return "SHA_256";
		case CALG_SHA_384:			return "SHA_384";
		case CALG_SHA_512:			return "SHA_512";
		case CALG_RSA_KEYX:			return "RSA_KEYX";
		case CALG_RSA_SIGN:			return "RSA_SIGN";
		case CALG_DH_EPHEM:			return "DH_EPHEM";
		case CALG_ECDH:				return "ECDH";
		case CALG_ECDH_EPHEM:		return "ECDH_EPHEM";
		default:
			sprintf_s(lastError, "0x%X", algId);
			return lastError;
		}
	}

	bool SetLastError(char *error, HRESULT hr = S_OK)
	{
		lastErrorCode = hr;
		lastErrorWide[0] = L'\0';
		if (hr != S_OK)
		{
			DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
				NULL, hr, 0, lastErrorWide, _countof(lastErrorWide), NULL);
			if (!length)
				lastErrorWide[0] = L'\0';
			while (length && (lastErrorWide[length - 1] == L'\r' || lastErrorWide[length - 1] == L'\n'))
				lastErrorWide[--length] = L'\0';
			char message[1024] = {};
			WideCharToMultiByte(CP_ACP, 0, lastErrorWide, -1, message, _countof(message), NULL, NULL);
			_snprintf_s(lastError, _TRUNCATE, "%s%s%s (0x%08X)",
				error ? error : "", error && message[0] ? ". " : "", message, static_cast<unsigned>(hr));
		}
		else
			strcpy_s(lastError, error ? error : "");
		return false;
	}
};

// Encryption/decryption plugin based on TLS session

struct TLSPlugin : public IPlugin
{
	TLSSession		session;
	DynBuffer	    encBuffer, decBuffer, decPlain;
	int             wanted;
	ClientConnection &connection;

	TLSPlugin(TLSSession &s, ClientConnection &c) : session(s), connection(c) { }

	virtual ~TLSPlugin() { }

	virtual BYTE *TransformBuffer(BYTE *pDataBuffer, int nDataLen, int *pnTransformedDataLen)
	{
		if (!session.Send(pDataBuffer, nDataLen, encBuffer))
			SetLastError(session.lastError);
		*pnTransformedDataLen = encBuffer.size;
		encBuffer.size = 0;
		return encBuffer.buffer;
	}

	virtual BYTE *RestoreBuffer(BYTE *pTransBuffer, int nTransDataLen, int *pnRestoredDataLen)
	{
		if (!pTransBuffer)
		{
			wanted = nTransDataLen;
			if (decPlain.GetAvailable() >= wanted)
			{
				*pnRestoredDataLen = 0;
				return decBuffer.buffer; // anything non-NULL
			}
			*pnRestoredDataLen = 1;
			BYTE *dst = decBuffer.EnsureFree(*pnRestoredDataLen);
			decBuffer.size += *pnRestoredDataLen;
			return dst;
		}
		if (decBuffer.GetAvailable() > 0)
		{
			DynBuffer outBuffer;
			if (!session.Receive(decBuffer, decPlain, outBuffer))
				SetLastError(session.lastError);
			if (outBuffer.GetAvailable() > 0 &&
				!connection.Write((char *)outBuffer.GetHead(), outBuffer.GetAvailable(), false))
				SetLastError("TLS handshake response could not be sent");
		}
		if (decPlain.GetAvailable() >= wanted)
		{
			*pnRestoredDataLen = wanted;
			memcpy(pTransBuffer, decPlain.GetHead(), wanted);
			decPlain.pos += wanted;
		}
		else
			*pnRestoredDataLen = -1;
		return NULL;
	}

private:
	static bool SetLastError(char *error)
	{
		vnclog.Print(0, _T("TLSPlugin: %s\n"), error);
		wchar_t werror[256];
		MultiByteToWideChar(CP_UTF8, 0, error, -1, werror, 256);
		throw WarningException(werror);
		return false;
	}
};

// VeNCrypt subtype constants are now in rfb/rfbproto.h (secTypePlain, secTypeTLSNone, etc.).

static const TCHAR *ThumbprintSection = _T("thumbprint");

struct ThumbHost
{
	TCHAR *key, *fname;

	ThumbHost(TCHAR *k, TCHAR *f) : key(k), fname(f) { }

	bool CompareThumbprint(TCHAR *hex)
	{ 
		TCHAR buf[256] = { 0 };
		GetPrivateProfileString(ThumbprintSection, key, NULL, buf, _countof(buf), fname);
		return _tcscmp(hex, buf) == 0;
	}
	
	void SaveThumbprint(TCHAR *hex) { WritePrivateProfileString(ThumbprintSection, key, hex, fname); }
};

static bool GetCertificateThumbprint(PCCERT_CONTEXT pCert, TCHAR *hex, int hexsize)
{
	BYTE thumb[64] = { 0 };
	DWORD size = sizeof(thumb);
	if (!pCert || !CertGetCertificateContextProperty(pCert, CERT_HASH_PROP_ID, thumb, &size))
		return false;
	if (hexsize <= 0 || size == 0 || size > static_cast<DWORD>(hexsize / 3))
		return false;
	_stprintf_s(hex, hexsize, _T("%02x"), thumb[0]);
	for (DWORD i = 1; i < size; i++)
		_stprintf_s(hex + _tcslen(hex), hexsize - _tcslen(hex), _T("-%02x"), thumb[i]);
	return true;
}

void ClientConnection::AuthVeNCrypt()
{
	int version, temp, size, subType;
	auto SetLastError = [](char *error)
	{
		vnclog.Print(0, _T("AuthVeNCrypt: %hs\n"), error);
		wchar_t werror[256];
		MultiByteToWideChar(CP_UTF8, 0, error, -1, werror, 256);
		throw WarningException(werror);
	};

	version = 0;
	ReadExact((char *)&version, 2);
	vnclog.Print(0, _T("AuthVeNCrypt: raw version bytes %02x %02x\n"), ((unsigned char*)&version)[0], ((unsigned char*)&version)[1]);
	version = Swap16IfLE(version);
	if (version >= 2)
	{
		version = Swap16IfLE(2);
		WriteExact((char *)&version, 2);
	}
	else
	{
		version = 0;
		WriteExact((char *)&version, 2);
		return SetLastError("Unsupported version");
	}
	temp = 0;
	ReadExact((char *)&temp, 1);
	if (temp)
		return SetLastError("Server reported unsupported version");
	size = 0;
	ReadExact((char *)&size, 1);
	subType = -1;
	for (int i = 0; i < size; i++)
	{
		ReadExact((char *)&temp, 4);
		{
			temp = Swap32IfLE(temp);
			// Prefer SASL subtypes (X509SASL > others) so an updated viewer
			// uses SCRAM(-PLUS) when the server offers it; servers that don't
			// list SASL keep the previous first-supported-wins behaviour.
			// Anonymous TLS* subtypes (257-259, 264, 266) are not supported:
			// Schannel cannot do anonymous TLS.
			switch (temp)
			{
			case secTypeX509MsLogonIII:
				subType = temp;   // exclusive when server policy requires MS-Logon
				break;
			case secTypeX509SASL:
				if (subType != secTypeX509MsLogonIII)
					subType = temp;   // strongest standard subtype: SASL over X509 TLS
				break;
			case secTypeX509None:
			case secTypeX509Vnc:
			case secTypeX509Plain:
			case secTypeTokenTLS:
			case rfbVncAuth:
			case secTypePlain:
				if (subType < 0)
					subType = temp;
				break;
			}
		}
	}
	if (subType < 0)
		return SetLastError("No valid sub-type");
	m_lastVeNCryptSubType = subType;
	temp = Swap32IfLE(subType);
	WriteExact((char *)&temp, 4);

	// tls-server-end-point (RFC 5929) channel binding data, filled after the
	// TLS handshake when a certificate-bearing subtype was negotiated.
	std::vector<BYTE> endpointHash;

	// if standard RFB type negotiated -> no further msgs and no TLS session
	if (subType >= 256) {
		// VeNCrypt spec (rfbproto 7.2.4) requires a 0x01 Ack before TLS for
		// TLS/X509 subtypes. Read it with the normal connection timeout so a
		// delayed Ack cannot be mistaken for the first byte of a TLS record.
		temp = 0;
		ReadExact((char *)&temp, 1);
		if (temp != 1)
			return SetLastError("Server unsupported sub-type");

		// start TLS on existing connection
		TLSSession session;
		session.Init(m_host);
		DynBuffer inbuf, outbuf;
		while (TRUE)
		{
			if (!session.Handshake(inbuf, outbuf))
				return SetLastError(session.lastError);
			size = outbuf.GetAvailable();
			if (size > 0)
			{
				WriteExact((char *)outbuf.GetHead(), size);
				outbuf.size = 0;
			}
			if (session.IsReady())
				break;
			size = 1;
			inbuf.EnsureFree(size);
			ReadExact((char *)inbuf.GetTail(), size);
			inbuf.size += size;
		}
		if (!session.ValidateRemoteCertificate())
		{
			TCHAR key[MAX_HOST_NAME_LEN];
			_stprintf_s(key, MAX_HOST_NAME_LEN, _T("%s:%d"), m_host, m_port);
			ThumbHost host(key, m_opts->getDefaultOptionsFileName());
			TCHAR hex[256] = { 0 };
			bool done = false;
			if (GetCertificateThumbprint(session.pRemoteCert, hex, _countof(hex)) && host.CompareThumbprint(hex))
				done = true;
			while (!done)
			{
				int nButtonPressed = 0;
				std::wstring reason;
				switch (session.lastErrorCode)
				{
				case CERT_E_UNTRUSTEDROOT: reason = ViewerText(IDS_CERT_UNTRUSTED_ROOT); break;
				case CERT_E_CN_NO_MATCH: reason = ViewerText(IDS_CERT_NAME_MISMATCH); break;
				case CERT_E_EXPIRED: reason = ViewerText(IDS_CERT_EXPIRED); break;
				default: reason = session.lastErrorWide; break;
				}
				if (reason.empty())
					reason = ViewerText(IDS_CERT_UNKNOWN_ERROR);
				wchar_t errorCode[16];
				swprintf_s(errorCode, L"0x%08X", static_cast<unsigned>(session.lastErrorCode));
				const auto message = reason + L" (" + errorCode + L")\n\n" + ViewerText(IDS_CERT_CONTINUE);
				const auto title = ViewerText(IDS_L88);
				const auto instruction = ViewerText(IDS_CERT_INVALID);
				const auto view = ViewerText(IDS_CERT_VIEW);
				const auto remember = ViewerText(IDS_CERT_REMEMBER);
				TASKDIALOGCONFIG tc = { 0 };
				const TASKDIALOG_BUTTON buttons[] = { { IDNO, view.c_str() } };
				BOOL bPersist = FALSE;
				tc.cbSize = sizeof(tc);
				tc.dwFlags = TDF_SIZE_TO_CONTENT;
				tc.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
				tc.pszWindowTitle = title.c_str();
				tc.hInstance = m_hInstResDLL;
				tc.pszMainIcon = MAKEINTRESOURCEW(IDR_TRAY);
				tc.pszMainInstruction = instruction.c_str();
				tc.pszContent = message.c_str();
				tc.pButtons = buttons;
				tc.cButtons = _countof(buttons);
				tc.nDefaultButton = 1;
				tc.pszVerificationText = remember.c_str();
				TaskDialogIndirect(&tc, &nButtonPressed, NULL, &bPersist);
				switch (nButtonPressed)
				{
				case IDNO:
				{
					BOOL changed = FALSE;
					CRYPTUI_VIEWCERTIFICATE_STRUCT vc = { 0 };
					vc.dwSize = sizeof(vc);
					vc.hwndParent = m_hwndStatus;
					vc.pCertContext = session.pRemoteCert;
					CryptUIDlgViewCertificate(&vc, &changed);
					break;
				}
				case IDCANCEL:
					Pressed_Cancel = true;
					if (!session.Shutdown(outbuf))
						return SetLastError(session.lastError);
					size = outbuf.GetAvailable();
					if (size > 0)
					{
						WriteExact((char *)outbuf.GetHead(), size);
						outbuf.size = 0;
					}
					throw CancelException(L"Authentication cancelled");
					break;
				default:
					if (bPersist)
						host.SaveThumbprint(hex);
					done = true;
					break;
				}
			}
		}
		// Hash the certificate the server presented while session.pRemoteCert
		// is still valid — TLSPlugin's move ctor takes ownership afterwards.
		if (session.pRemoteCert)
			ChannelBinding::ServerEndPointHash(session.pRemoteCert, endpointHash);
		m_fUsePlugin = true;
		m_pPluginInterface = new TLSPlugin(session, *this);

		// Human-readable encryption summary for the status window, e.g.
		// "VeNCrypt X509-SASL — TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384".
		const char* subName =
			subType == secTypeX509None  ? "X509-None"  :
			subType == secTypeX509Vnc   ? "X509-Vnc"   :
			subType == secTypeX509Plain ? "X509-Plain" :
			subType == secTypeX509SASL  ? "X509-SASL"  :
			subType == secTypeTokenTLS  ? "TokenTLS"   :
			subType == secTypeX509MsLogonIII ? "X509-MSLogonIII" : "?";
		char cipherA[128] = "TLS";
		if (session.cipherSuite[0])
			WideCharToMultiByte(CP_UTF8, 0, session.cipherSuite, -1, cipherA, sizeof(cipherA), NULL, NULL);
		_snprintf_s(m_veNCryptDesc, _countof(m_veNCryptDesc), _TRUNCATE,
		            "VeNCrypt %s\n%s", subName, cipherA);
	}
	switch (subType)
	{
	case secTypeX509MsLogonIII:
		AuthMsLogonIII();
		break;
	case secTypeX509SASL:
		AuthSasl(endpointHash.empty() ? NULL : endpointHash.data(), endpointHash.size());
		if (m_saslMech[0])
		{
			// Insert " (MECH)" at end of the first line of m_veNCryptDesc
			// (before the '\n' that prefixes the cipher suite).
			char* nl = strchr(m_veNCryptDesc, '\n');
			char tail[256];
			snprintf(tail, sizeof(tail), " (%s)%s", m_saslMech, nl ? nl : "");
			if (nl) *nl = '\0';
			strncat_s(m_veNCryptDesc, _countof(m_veNCryptDesc), tail, _TRUNCATE);
		}
		break;
	case secTypeX509None:
		// do nothing
		break;
	case rfbVncAuth:
	case secTypeX509Vnc:
		AuthVnc();
		break;
	case secTypePlain:
	case secTypeX509Plain:
		{
			char _tlsUser[256]={0}, _tlsPasswd[256]={0};
			if (strlen(m_clearPasswd) == 0)
			{
				AuthDialog ad;
				ad.SetStatusWindow(m_hwndStatus, m_opts->m_ClassName);
				if (!ad.DoDialog(dtUserPass, m_host, m_port))
					throw CancelException(L"Authentication cancelled");
				strcpy_s(_tlsUser, 256, ad.m_user);
				strcpy_s(_tlsPasswd, 256, ad.m_passwd);
			} else {
				strcpy_s(_tlsUser, 256, m_cmdlnUser);
				strcpy_s(_tlsPasswd, 256, m_clearPasswd);
			}
			temp = (int)strlen(_tlsUser);
			temp = Swap32IfLE(temp);
			WriteExact((char *)&temp, 4);
			temp = (int)strlen(_tlsPasswd);
			temp = Swap32IfLE(temp);
			WriteExact((char *)&temp, 4);
			WriteExact(_tlsUser, (int)strlen(_tlsUser));
			WriteExact(_tlsPasswd, (int)strlen(_tlsPasswd));
		}
		break;
	case secTypeTokenTLS:
		{
			char _tlsUser[256] = {0}, _tlsToken[65] = {0};
			bool usedSessionToken = false;

			if (m_opts->m_sessionToken[0] != '\0' &&
			    m_opts->m_cmdlnUser[0] != '\0')
			{
				strcpy_s(_tlsUser, 256, m_opts->m_cmdlnUser);
				strcpy_s(_tlsToken, 65, m_opts->m_sessionToken);
				usedSessionToken = true;
			}
			else if (m_opts->m_token[0] == '\0')
			{
				AuthDialog ad;
				ad.SetStatusWindow(m_hwndStatus, m_opts->m_ClassName);
				if (!ad.DoDialog(dtUserToken, m_host, m_port))
					throw CancelException(L"Authentication cancelled");
				strcpy_s(_tlsUser, 256, ad.m_user);
				strcpy_s(_tlsToken, 65, ad.m_passwd);
				strcpy_s(m_opts->m_cmdlnUser, _countof(m_opts->m_cmdlnUser), ad.m_user);
			}
			else
			{
				strcpy_s(_tlsUser, 256, m_opts->m_cmdlnUser);
				strcpy_s(_tlsToken, 65, m_opts->m_token);
			}
			size_t tokenLen = strlen(_tlsToken);
			if (tokenLen < 6 || tokenLen > 64)
				return SetLastError("Token must be 6-64 ASCII characters");
			uint8_t uvncHeader[8] = {
				'U', 'V', 'N', 'C',
				uvncTokenProtoMajor, uvncTokenProtoMinor,
				(uint8_t)(usedSessionToken ? uvncTokenAuthSession : uvncTokenAuthPrimary),
				(uint8_t)uvncTokenFlagRequestSession
			};
			WriteExact((char *)uvncHeader, sizeof(uvncHeader));
			temp = (int)strlen(_tlsUser);
			temp = Swap32IfLE(temp);
			WriteExact((char *)&temp, 4);
			temp = (int)tokenLen;
			temp = Swap32IfLE(temp);
			WriteExact((char *)&temp, 4);
			WriteExact(_tlsUser, (int)strlen(_tlsUser));
			WriteExact(_tlsToken, (int)tokenLen);

			// Remember whether the session token was used so a later failure can
			// clear it and fall back to prompting for a fresh TOTP.
			if (usedSessionToken)
				m_lastVeNCryptSubType |= 0x80000000;
		}
		break;
	default:
		return SetLastError("Cannot complete sub-type authentication");
	}
}

// ISaslTransport over ClientConnection::ReadExact/WriteExact. By this point
// the TLSPlugin is installed, so all bytes are transparently encrypted.
namespace
{
	class ConnTransport : public ISaslTransport
	{
	public:
		explicit ConnTransport(ClientConnection* conn) : m_conn(conn) {}
		bool SendAll(const void* data, size_t len) override
		{
			try { m_conn->WriteExact((char*)data, (int)len); }
			catch (...) { return false; }
			return true;
		}
		bool RecvAll(void* data, size_t len) override
		{
			try { m_conn->ReadExact((char*)data, (int)len); }
			catch (...) { return false; }
			return true;
		}
	private:
		ClientConnection* m_conn;
	};
}

// QEMU-compatible SASL client exchange for VeNCrypt subtypes 263/264.
// The SASL SecurityResult u32 is read by the caller (AuthenticateServer).
// cbData/cbDataLen: tls-server-end-point hash of the server cert, or empty.
void ClientConnection::AuthSasl(uint8_t* cbData, size_t cbDataLen)
{
	auto SetLastError = [](char *error)
	{
		vnclog.Print(0, _T("AuthSasl: %s\n"), error);
		wchar_t werror[256];
		MultiByteToWideChar(CP_UTF8, 0, error, -1, werror, 256);
		throw WarningException(werror);
	};

	ConnTransport transport(this);
	std::vector<uint8_t> cb(cbData, cbData + cbDataLen);

	// S->C mechanism list
	std::string mechlist;
	if (!SaslWire::ReadString(&transport, SaslWire::kMaxSaslData, mechlist))
		return SetLastError("Failed to read SASL mechanism list");
	vnclog.Print(0, _T("AuthSasl: server mechs '%hs'\n"), mechlist.c_str());

	// Pick a mechanism by token so "SCRAM-SHA-256" cannot match inside
	// "SCRAM-SHA-256-PLUS". Prefer -PLUS when we have binding data, then
	// plain SCRAM-SHA-256.
	bool hasPlus = false, hasScram = false;
	{
		size_t pos = 0;
		while (pos <= mechlist.size())
		{
			size_t end = mechlist.find(',', pos);
			if (end == std::string::npos) end = mechlist.size();
			std::string m = mechlist.substr(pos, end - pos);
			if (m == "SCRAM-SHA-256-PLUS") hasPlus = true;
			else if (m == "SCRAM-SHA-256") hasScram = true;
			pos = end + 1;
		}
	}
	std::string mech;
	if (hasPlus && !cb.empty())
		mech = "SCRAM-SHA-256-PLUS";
	else if (hasScram)
		mech = "SCRAM-SHA-256";
	else
		return SetLastError("No usable SASL mechanism");
	strncpy_s(m_saslMech, _countof(m_saslMech), mech.c_str(), _TRUNCATE);
	vnclog.Print(0, _T("AuthSasl: using mech '%hs'%s\n"), mech.c_str(),
	             mech == "SCRAM-SHA-256-PLUS" ? " (channel-bound)" : "");
	if (!SaslWire::WriteString(&transport, mech))
		return SetLastError("Failed to send SASL mechanism");

	// Credentials
	char user[256] = {0}, passwd[256] = {0};
	if (strlen(m_clearPasswd) == 0)
	{
		AuthDialog ad;
		ad.SetStatusWindow(m_hwndStatus, m_opts->m_ClassName);
		if (!ad.DoDialog(dtUserPass, m_host, m_port))
			throw CancelException(L"Authentication cancelled");
		strcpy_s(user, ad.m_user);
		strcpy_s(passwd, ad.m_passwd);
	}
	else
	{
		strcpy_s(user, m_cmdlnUser);
		strcpy_s(passwd, m_clearPasswd);
	}

	// SCRAM-SHA-256(-PLUS): cbData is only bound into the exchange for the
	// -PLUS mechanism; for plain SCRAM we still send the "y,," GS2 header to
	// signal that we would have used binding had it been offered.
	static const std::vector<uint8_t> kEmptyCb;
	const std::vector<uint8_t>& cbForMech = (mech == "SCRAM-SHA-256-PLUS") ? cb : kEmptyCb;
	bool supportsCb = !cb.empty();
	std::string firstMsg, firstBare, nonce, gs2Header;
	if (!ScramSha256::ClientFirst(user, cbForMech, supportsCb,
	                              firstMsg, firstBare, nonce, gs2Header))
		return SetLastError("SCRAM client-first failed");
	if (!SaslWire::WriteData(&transport, firstMsg.data(), firstMsg.size()))
		return SetLastError("Failed to send SCRAM client-first");

	std::vector<uint8_t> serverFirst;
	bool isNull = false, complete = false;
	if (!SaslWire::ReadStep(&transport, serverFirst, isNull, complete) || isNull || complete)
		return SetLastError("Malformed SCRAM server-first");

	std::string finalMsg;
	std::vector<uint8_t> expectedSig;
	if (!ScramSha256::ClientFinal(serverFirst, passwd, firstBare, nonce,
	                              gs2Header, cbForMech, finalMsg, expectedSig))
		return SetLastError("SCRAM client-final failed");
	if (!SaslWire::WriteData(&transport, finalMsg.data(), finalMsg.size()))
		return SetLastError("Failed to send SCRAM client-final");

	std::vector<uint8_t> serverFinal;
	if (!SaslWire::ReadStep(&transport, serverFinal, isNull, complete) || !complete)
		return SetLastError("Malformed SCRAM server-final");
	if (!ScramSha256::ClientVerifyServerFinal(serverFinal, expectedSig.data()))
		return SetLastError("SCRAM server signature invalid");
}
