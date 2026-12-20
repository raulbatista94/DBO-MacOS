
#pragma once

#include "Table.h"
#include "../../NtlLib/Shared/NtlPlatform/NtlWide.h"

const DWORD		DBO_MAX_LENGTH_VEHICLE_MODEL_NAME = 32;

// Vehicles that fly like a character does (air jump, up/down, air dash and accel) instead of driving on the
// ground. The rider needs no air skill: the vehicle is what flies. The driver is hidden in these (bySRPType 0):
// in the air the client lets the driver's own flight states move it, and the vehicle follows the driver.
const TBLIDX	VEHICLE_TBLIDX_PROTOTYPE_SAIYAN_POD = 65;
inline bool		IsFlyingVehicle(TBLIDX vehicleTblidx) { return vehicleTblidx == VEHICLE_TBLIDX_PROTOTYPE_SAIYAN_POD; }

#pragma pack(push, 4)
struct sVEHICLE_TBLDAT : public sTBLDAT
{
	sVEHICLE_TBLDAT()
	{
	};

public:
	char			szModelName[ DBO_MAX_LENGTH_VEHICLE_MODEL_NAME + 1 ];
	BYTE			bySRPType;
	BYTE			bySpeed;
	BYTE			byVehicleType;
	WORD			wRunHeight;
	BYTE			byPersonnel;

public:

	virtual int GetDataSize()
	{
		return sizeof(*this) - sizeof(void*);
	}
};
#pragma pack(pop)

class CVehicleTable : public CTable
{
public:
	CVehicleTable(void);
	virtual	~CVehicleTable(void);

	bool			Create(DWORD dwCodePage);
	void			Destroy();

protected:
	void			Init();

public:
	sTBLDAT*		FindData(TBLIDX tblidx); 

protected:
	const WCHAR**			GetSheetListInWChar() { return &(CVehicleTable::m_pwszSheetList[0]); }
	void*			AllocNewTable(const WCHAR* pwszSheetName, DWORD dwCodePage);
	bool			DeallocNewTable(void* pvTable, const WCHAR* pwszSheetName);
	bool			AddTable(void * pvTable, bool bReload, bool bUpdate);
	bool			SetTableData(void* pvTable, const WCHAR* pwszSheetName, NtlWString* pstrDataName, BSTR bstrData);

public:
	virtual bool	LoadFromBinary(CNtlSerializer& serializer, bool bReload, bool bUpdate);
	virtual bool	SaveToBinary(CNtlSerializer& serializer);

private:
	static const WCHAR*	m_pwszSheetList[];
};