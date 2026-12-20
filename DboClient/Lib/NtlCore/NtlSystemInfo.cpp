#include "precomp_ntlcore.h"
#include "../../../NtlLib/Shared/NtlPlatform/NtlWide.h"
#include "NtlSystemInfo.h"

#ifdef _WIN32
#include <lm.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#endif
#include "NtlDebug.h"


#pragma comment(lib, "Netapi32.lib")

#ifndef _WIN32
// The MAC address of the first Ethernet / Wi-Fi interface that has one (en0 on a Mac), as the Windows version reports.
const BYTE* GetSystemMacAddress()
{
	static unsigned char acMACAddress[6];
	struct ifaddrs* pInterfaces = NULL;
	if( getifaddrs(&pInterfaces) != 0 )
		return NULL;

	const BYTE* pResult = NULL;
	for( struct ifaddrs* pInterface = pInterfaces; pInterface; pInterface = pInterface->ifa_next )
	{
		if( !pInterface->ifa_addr || pInterface->ifa_addr->sa_family != AF_LINK || (pInterface->ifa_flags & IFF_LOOPBACK) )
			continue;
		const struct sockaddr_dl* pLink = (const struct sockaddr_dl*)pInterface->ifa_addr;
		if( pLink->sdl_alen != 6 )
			continue;
		memcpy(acMACAddress, LLADDR(pLink), 6);
		pResult = acMACAddress;
		if( strncmp(pInterface->ifa_name, "en", 2) == 0 )
			break;
	}
	freeifaddrs(pInterfaces);
	return pResult;
}
#else
const BYTE* GetSystemMacAddress()
{
	WKSTA_TRANSPORT_INFO_0*	pwkti;                  // Allocate data structure for Netbios
	DWORD					dwEntriesRead;
	DWORD					dwTotalEntries;
	BYTE					*pbBuffer;
	static unsigned char	acMACAddress[6];

	// Get MAC address via NetBios's enumerate function
	NET_API_STATUS dwStatus = NetWkstaTransportEnum(NULL,					// [in]  server name
													0,						// [in]  data structure to return
													&pbBuffer,				// [out] pointer to buffer
													MAX_PREFERRED_LENGTH,	// [in]  maximum length
													&dwEntriesRead,			// [out] counter of elements actually enumerated
													&dwTotalEntries,		// [out] total number of elements that could be enumerated
													NULL);					// [in/out] resume handle

	if( NERR_Success != dwStatus )
	{
		DBO_FAIL("Fail read MAC address");
		return NULL;
	}

	pwkti = (WKSTA_TRANSPORT_INFO_0 *)pbBuffer;		// type cast the buffer

	// first address is 00000000, skip it
	for( DWORD dwLoop = 1 ; dwLoop < dwEntriesRead; dwLoop++ )            
	{
		// enumerate MACs and print
		swscanf((WCHAR *)pwkti[dwLoop].wkti0_transport_address, NTL_W("%2hx%2hx%2hx%2hx%2hx%2hx"), 
				&acMACAddress[0], &acMACAddress[1], &acMACAddress[2],
				&acMACAddress[3], &acMACAddress[4], &acMACAddress[5]);
	}

	// Release pbBuffer allocated by above function
	dwStatus = NetApiBufferFree(pbBuffer);

	if( NERR_Success != dwStatus )
		DBO_FAIL("Fail free buffer NetAPI");

	return acMACAddress;
}
#endif // !_WIN32
