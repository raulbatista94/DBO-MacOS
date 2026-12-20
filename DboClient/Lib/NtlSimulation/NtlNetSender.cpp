#include "precomp_ntlsimulation.h"
#include "NtlNetSender.h"

// shared
#include "NtlClientNet.h"
#include "NtlPacketCommon.h"
#ifdef __APPLE__
#include "NtlPacketUG.h"
#endif

// core
#include "NtlDebug.h"
#include "NtlCoreUtil.h"

// simulation
#include "NtlSLEvent.h"
#include "NtlSLEventFunc.h"


NotifyNetSendPacketFunc CNtlNetSender::m_fnSendPacket = NULL;

CNtlNetSender::CNtlNetSender()
{
	m_hSocketId = INVALID_HSERVER;
	m_pNet = NULL;
}

void CNtlNetSender::CallNotifySendPacket(void *pData)
{
	if(m_fnSendPacket)
		(*m_fnSendPacket)(pData);
}

void CNtlNetSender::SetData(HSERVER hSocketId, CNtlClientNet *pNet, RwBool bAsync /*= FALSE*/)
{
	m_hSocketId = hSocketId;
	m_pNet = pNet;
}

#ifdef __APPLE__
#include <execinfo.h>
#endif
bool CNtlNetSender::SendPacket(RwInt32 iDataLen, void *pData)
{
	if(m_pNet == NULL || m_hSocketId == INVALID_HSERVER)
		return 0;

#ifdef __APPLE__
	if (getenv("OPENDBO_TRACE") && iDataLen >= 2)
	{
		static bool s_bOnce = false;
		if (!s_bOnce) { s_bOnce = true; fprintf(stderr, "[OpenDBO opcode] enum: CLIENT_INFO_NFY=%d CHIP_FUSION=%d CASHITEM_BUY=%d AUTH_KEY_COMM=%d CHAR_READY=%d END=%d\n", (int)UG_CLIENT_INFO_NFY, (int)UG_CHIP_FUSION_REQ, (int)UG_CASHITEM_BUY_REQ, (int)UG_AUTH_KEY_FOR_COMMUNITY_SERVER_REQ, (int)UG_CHAR_READY, (int)UG_OPCODE_END); }
		fprintf(stderr, "[OpenDBO opcode] send %u (%d bytes)\n", (unsigned)*(WORD*)pData, (int)iDataLen);
		if (getenv("OPENDBO_TRACE_OPCODE") && atoi(getenv("OPENDBO_TRACE_OPCODE")) == (int)*(WORD*)pData)
		{
			void* frames[16];
			backtrace_symbols_fd(frames, backtrace(frames, 16), 2);
		}
	}
#endif
    bool bError = m_pNet->PushPacket(m_hSocketId, pData, iDataLen); 

	CallNotifySendPacket(pData);

	CNtlSLEventGenerator::NotifySendPacket(pData); 

	if(!bError)
	{
		CNtlSLEventGenerator::NetSendError(this); 

		m_pNet = NULL;
		m_hSocketId = INVALID_HSERVER;
	}

	return bError;
}


void CNtlNetSender::LinkNotifySendPacketFunc(NotifyNetSendPacketFunc fnSendPacket)
{
	NTL_ASSERT(m_fnSendPacket == NULL, "CNtlNetSender::LinkNotifySendPacketFunc");

	m_fnSendPacket = fnSendPacket;
}

void CNtlNetSender::UnLinkNotifySendPacket(void)
{
	m_fnSendPacket = NULL;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////////////

NtlVirtualNetSenderFunc CNtlVirtualNetSender::m_fnNetCallback;

CNtlVirtualNetSender::CNtlVirtualNetSender()
{
}

void CNtlVirtualNetSender::SetVirtualNetSenderFunction(NtlVirtualNetSenderFunc fnNetCallback)
{
	m_fnNetCallback = fnNetCallback;
}

bool CNtlVirtualNetSender::SendPacket(RwInt32 iDataLen, void *pData)
{
	CallNotifySendPacket(pData);

	if(m_fnNetCallback)
	{
		return (*m_fnNetCallback)(iDataLen, pData);
	}

	return true;
}
