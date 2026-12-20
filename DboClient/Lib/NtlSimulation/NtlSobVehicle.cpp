#include "precomp_ntlsimulation.h"
#include "NtlSobVehicle.h"

// core
#include "NtlDebug.h"

// presentation
#include "NtlPLCharacter.h"

// simulation
#include "NtlSobManager.h"
#include "NtlSobVehicleAttr.h"
#include "NtlSobVehicleProxy.h"
#include "NtlSobCharProxy.h"
#include "NtlSobCharProxyDecoration.h"
#include "NtlSLEvent.h"
#include "NtlFSMVehicleActLayer.h"
#include "NtlSLLogic.h"
#include "NtlSLEventFunc.h"
#include "NtlFSMDef.h"
#include "NtlSobProxySystemEffect.h" // for delete


DEFINITION_MEMORY_POOL( CNtlSobVehicle )


CNtlSobVehicle::CNtlSobVehicle( void )
{
	SetFlags( SLFLAG_ADD_UPDATE | SLFLAG_OBJECT_COLLISION | SLFLAG_CAN_SWIMMING | SLFLAG_FALLING_ENABLE );

	m_pBeData = NULL;

	m_bAttachDriver = FALSE;

	// Centimeter 단위로 계산함
	m_fRideOnOffAccel		= 200.f;
	m_fRideOnOffMaxSpeed	= 200.f;
	m_fRideOnOffCurSpeed	= 0.f;
	m_fTargetRideOnHeight	= 0.f;
	m_fCurRideOnHeight		= 0.f;

	m_bFlying				= FALSE;
	m_fFlightTime			= 0.f;
}

CNtlSobVehicle::~CNtlSobVehicle( void )
{
}

RwBool CNtlSobVehicle::Create( void )
{
	SetClassName( SLCLASS_NAME_VEHICLE );

	m_pSobProxy = NTL_NEW CNtlSobVehicleProxy;
	m_pSobProxy->Create( 0 );
	m_pSobProxy->SetSobObj( this );

	m_pBeData = NTL_NEW CNtlBeCharData; 

	if ( !CNtlSobActor::Create() )
	{
		return FALSE;
	}

	m_pSobProxySystemEffect = NULL;

	return TRUE;
}

void CNtlSobVehicle::Destroy(void)
{
	if (m_pSobProxySystemEffect)
	{
		CNtlSob* pDriver = GetNtlSobManager()->GetSobObject(GetOwnerID());
		if (pDriver)
		{
			pDriver->GetSobProxy()->RemoveVisualSystemEffectAlpha(m_pSobProxySystemEffect);
		}
		else
		{
			delete m_pSobProxySystemEffect;
		}
	}

	NTL_DELETE( m_pBeData );

	CNtlSobActor::Destroy();
}

void CNtlSobVehicle::Update( RwReal fElapsed )
{
	CNtlSobActor::Update( fElapsed );

	UpdateFlight( fElapsed );

	UpdateRideOnHeight( fElapsed );

	UpdateAttachDriverAndVehicle( fElapsed );
}

void CNtlSobVehicle::HandleEvents( RWS::CMsg& pMsg )
{
	if ( pMsg.Id == g_EventSobCreate )
	{
		SNtlEventSobVehicleCreate* pSobCreate = reinterpret_cast<SNtlEventSobVehicleCreate*>(pMsg.pData);

		SetPosition( &pSobCreate->vLoc );
		SetDirection( &pSobCreate->vDir );

		GetSobAttr()->HandleEvents( pMsg );

		GetSobProxy()->HandleEvents( pMsg );

		m_pFSMLayer = NTL_NEW CNtlFSMVehicleActLayer;
		m_pFSMLayer->SetActor(this);

		if ( pSobCreate->bOwnerAvatar )
		{
			m_pFSMLayer->Create( SLCONTROLLER_VEHICLE ); 

			SetFlags( GetFlags() | SLFLAG_SERVER_SENDER );
		}
		else
		{
			m_pFSMLayer->Create( SLCONTROLLER_VEHICLE_SYNC ); 

			CNtlPLCharacter* pPLBike = (CNtlPLCharacter*)GetSobProxy()->GetPLMainEntity();
			pPLBike->SetPicking(TRUE);
		}

		RwV3d vResultPos, vResultDir;
		Logic_GetWorldSlop( this, pSobCreate->vLoc, pSobCreate->vDir, GetSobProxy()->GetPLEntityDepth() / 2.f, vResultPos, vResultDir );

		SetPosition( &vResultPos );
		SetDirection( &vResultDir );
	}

	CNtlSobActor::HandleEvents( pMsg );
}

void CNtlSobVehicle::AttachDriver( RwBool bAttachDriver )
{
	m_bAttachDriver = bAttachDriver;
	if (bAttachDriver)
	{
		if (m_pSobProxySystemEffect)
			return;

		// hide the driver
		CNtlSobVehicleAttr* pAttr = (CNtlSobVehicleAttr*)GetSobAttr();
		if (pAttr->GetVehicleTable()->bySRPType == 0) // avatar/player not visible when srp type is 0
		{
			CNtlSob* pDriver = GetNtlSobManager()->GetSobObject(GetOwnerID());
			m_pSobProxySystemEffect = pDriver->GetSobProxy()->AddVisualSystemEffectAlphaBlend(0.0f, 100000.0f, FALSE, TRUE);
		}
	}
}

RwReal CNtlSobVehicle::GetMaxRideOnHeight( void )
{
	return ((CNtlSobVehicleAttr*)GetSobAttr())->GetVehicleTable()->wRunHeight;
}

void CNtlSobVehicle::SetRideOnHeight( RwReal fRideOnHeight )
{
	m_fCurRideOnHeight = fRideOnHeight;
}

void CNtlSobVehicle::UpdateRideOnHeight( RwReal fElapsed )
{
	sCHARSTATE* pState = GetServerFullState();

	if ( ASPECTSTATE_VEHICLE == pState->sCharStateBase.aspectState.sAspectStateBase.byAspectStateId )
	{
		if (pState->sCharStateBase.aspectState.sAspectStateDetail.sVehicle.bIsEngineOn)
		{
			m_fTargetRideOnHeight = ((CNtlSobVehicleAttr*)GetSobAttr())->GetVehicleTable()->wRunHeight;
		}
		else
		{
			m_fTargetRideOnHeight = 0.f;
		}

		// 상승
		if ( m_fTargetRideOnHeight > m_fCurRideOnHeight )
		{
			m_fRideOnOffCurSpeed += m_fRideOnOffAccel * fElapsed;
			m_fRideOnOffCurSpeed = (m_fRideOnOffCurSpeed >= m_fRideOnOffMaxSpeed ? m_fRideOnOffMaxSpeed : m_fRideOnOffCurSpeed);

			m_fCurRideOnHeight += m_fRideOnOffCurSpeed * fElapsed;
			m_fCurRideOnHeight = (m_fCurRideOnHeight >= m_fTargetRideOnHeight ? m_fTargetRideOnHeight : m_fCurRideOnHeight);
		}
		// 하강
		else if ( m_fTargetRideOnHeight < m_fCurRideOnHeight )
		{
			m_fRideOnOffCurSpeed += m_fRideOnOffAccel * fElapsed;
			m_fRideOnOffCurSpeed = (m_fRideOnOffCurSpeed >= m_fRideOnOffMaxSpeed ? m_fRideOnOffMaxSpeed : m_fRideOnOffCurSpeed);

			m_fCurRideOnHeight -= m_fRideOnOffCurSpeed * fElapsed;
			m_fCurRideOnHeight = (m_fCurRideOnHeight <= m_fTargetRideOnHeight ? m_fTargetRideOnHeight : m_fCurRideOnHeight);
		}
		else
		{
			m_fRideOnOffCurSpeed	= 0.f;
			m_fCurRideOnHeight		= m_fTargetRideOnHeight;
		}
	}
	else
	{
		m_fRideOnOffCurSpeed	= 0.f;
		m_fTargetRideOnHeight	= 0.f;
		m_fCurRideOnHeight		= 0.f;
	}
}

RwBool CNtlSobVehicle::CanFly( void )
{
	CNtlSobVehicleAttr* pAttr = (CNtlSobVehicleAttr*)GetSobAttr();

	return pAttr && pAttr->GetVehicleTable() && IsFlyingVehicle( pAttr->GetVehicleTable()->tblidx );
}

void CNtlSobVehicle::StartFlight( void )
{
	if ( m_bFlying )
	{
		return;
	}

	m_bFlying = TRUE;
	m_fFlightTime = 0.f;

	// the vehicle stops its own ground movement: from now on it follows the driver
	CNtlSLEventGenerator::SobStateTransition( GetSerialID(), NTL_FSMSID_IDLE );
}

void CNtlSobVehicle::EndFlight( void )
{
	if ( !m_bFlying )
	{
		return;
	}

	m_bFlying = FALSE;

	// back on the ground the vehicle hovers again: it rises (UpdateRideOnHeight) from where it landed
	RwV3d vPos = GetPosition();
	SWorldHeightStuff sHStuff;
	Logic_GetWorldHeight( &vPos, sHStuff );
	m_fCurRideOnHeight = ( vPos.y - sHStuff.fFinialHeight ) * 100.f;
	m_fRideOnOffCurSpeed = 0.f;
}

void CNtlSobVehicle::UpdateFlight( RwReal fElapsed )
{
	CNtlSobActor* pDriver = (CNtlSobActor*)GetNtlSobManager()->GetSobObject( GetOwnerID() );

	if ( NULL == pDriver || !CanFly() )
	{
		EndFlight();
		return;
	}

	if ( !m_bFlying )
	{
		// a driver that is already flying (e.g. one that comes into view in the air)
		if ( pDriver->IsAirMode() )
		{
			StartFlight();
		}

		return;
	}

	m_fFlightTime += fElapsed;

	// the flight is over once the driver is back on the ground: the air states land it through falling
	// (the first half second leaves time for the take-off to reach the driver's states)
	RwUInt32 uiDriverState = Logic_GetActorStateId( pDriver );
	RwBool bDriverInTheAir = pDriver->IsAirMode() ||
							 uiDriverState == NTL_FSMSID_AIR_JUMP ||
							 uiDriverState == NTL_FSMSID_AIR_ACCEL ||
							 uiDriverState == NTL_FSMSID_JUMP ||
							 uiDriverState == NTL_FSMSID_FALLING;

	if ( m_fFlightTime > 0.5f && !bDriverInTheAir )
	{
		EndFlight();
	}
}

void CNtlSobVehicle::UpdateAttachDriverAndVehicle( RwReal fElapsed )
{
	if ( !m_bAttachDriver )
	{
		return;
	}

	CNtlSob* pDriver = GetNtlSobManager()->GetSobObject( GetOwnerID() );

	if ( NULL == pDriver )
	{
		return;
	}

	CNtlPLCharacter* pPLBike = (CNtlPLCharacter*)GetSobProxy()->GetPLMainEntity();

	if ( m_bFlying )
	{
		// the other way round: the vehicle is placed so that its seat is where the flying driver is
		RwV3d vSeatOffset = { 0.f, 0.f, 0.f };

		if ( pPLBike )
		{
			pPLBike->Update( fElapsed );

			RwFrame* pFrame = pPLBike->GetBoneByName( "Bike_Dummy" );
			if ( pFrame )
			{
				vSeatOffset = RwFrameGetLTM( pFrame )->pos - GetPosition();
			}
		}

		RwV3d vDir = pDriver->GetDirection();
		vDir.y = 0.f;
		if ( RwV3dNormalize( &vDir, &vDir ) > 0.001f )
		{
			SetDirection( &vDir );
		}

		RwV3d vPos = pDriver->GetPosition() - vSeatOffset;
		SetPosition( &vPos );
		return;
	}

	if ( pPLBike )
	{
		pPLBike->Update( fElapsed );

		RwFrame* pFrame = pPLBike->GetBoneByName( "Bike_Dummy" );

		if ( pFrame )
		{
			RwMatrix* pMat = RwFrameGetLTM( pFrame );

			pDriver->SetDirection( &pMat->at );
			pDriver->SetPosition( &pMat->pos );

			((CNtlSobCharProxy*)pDriver->GetSobProxy())->GetDecorationProxy()->UpdatePlayerNamePosition( pMat->pos, pDriver->GetSobProxy()->GetPLEntityHeight());

			pDriver->GetSobProxy()->GetPLMainEntity()->SetMatrix( *pMat );
		}
	}
}
